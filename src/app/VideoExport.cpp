#include "VideoExport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

#include "Documents.h"
#include "Format.h"
#include "KeymapLoader.h"
#include "KitLayout.h"
#include "KitLoader.h"
#include "KitView.h"
#include "Mp4Writer.h"
#include "MusicFile.h"
#include "SceneFrames.h"
#include "ScoreView.h"
#include "Text.h"
#include "Theme.h"
#include "core/Engine.h"
#include "core/KeyCode.h"
#include "core/Mapping.h"
#include "core/PadKinds.h"
#include "core/PeakLimiter.h"
#include "core/Performer.h"
#include "core/StandardPads.h"
#include "core/TempoFit.h"
#include "core/TrackPlayer.h"

namespace
{

constexpr double audioRate = 48000.0;
constexpr int audioBlock = 512;
constexpr int maxQueuedFrames = 6;                  // 그려 놓고 인코딩을 기다리는 프레임 (1080p 한 장이 8MB)
constexpr double maxTrackSeconds = 20.0 * 60.0;     // 반주를 여는 것과 같은 한도
constexpr double maxLengthSeconds = 30.0 * 60.0;
constexpr float preparedProgress = 0.30f;           // 진행률: 준비가 끝난 때
constexpr float sceneProgress = 0.05f;              // 진행률: 3D 그림에서 안 움직이는 것을 미리 그리는 몫
constexpr double drawBudgetMs = 12.0;               // 화면 스레드가 한 번에 그리는 시간. 그 사이사이에 화면이 움직인다

// 영상의 소리는 꼭대기가 이 크기를 넘지 않게 전체를 낮춘다 (-2 dB). AAC로 바꾸면 꼭대기가 1 dB쯤 더 올라가므로 여유를 둔다.
// 연주할 때는 넘치는 부분을 그 자리에서 눌러(softClip) 내보내지만, 여기서는 곡 전체를 알고 있으니 누르지 않고 맞춘다.
constexpr float mixCeiling = 0.8f;

// 맞추기 전의 소리를 16비트에 담아 둘 때 곱하는 값. 드럼(0.9까지)과 반주가 겹쳐 1을 넘어도 잘리지 않는다 (2.5까지).
constexpr float mixHeadroom = 0.4f;

struct Hit
{
    double seconds = 0.0;
    int pad = 0;
    float velocity = 1.0f;
};

struct KeyMove
{
    double seconds = 0.0;
    hvd::KeyCode key = hvd::invalidKey;
    bool down = false;
};

struct Choke
{
    double seconds = 0.0;
    int pad = 0;
};

/** 이 시각부터의 반주 상태. */
struct Transport
{
    double seconds = 0.0;
    int track = -1;         // 곡 번호. 없으면 -1
    bool playing = false;
    double song = 0.0;      // 이 시각의 곡 위치
    float speed = 1.0f;

    double songAt (double at) const noexcept    { return playing ? song + static_cast<double> (speed) * (at - seconds) : song; }
};

/** 3D 공연의 조명이 따를 타격의 종류. */
hvd::StageShow::Cue::Kind cueKindOf (std::string_view pad) noexcept
{
    using Kind = hvd::StageShow::Cue::Kind;

    switch (hvd::instrumentOfPad (pad))
    {
        case hvd::Instrument::kick:     return Kind::kick;
        case hvd::Instrument::snare:    return Kind::snare;
        case hvd::Instrument::crash:
        case hvd::Instrument::china:    return Kind::crash;
        default:                        return Kind::other;
    }
}

std::int64_t sampleOf (double seconds) noexcept
{
    return static_cast<std::int64_t> (std::llround (seconds * audioRate));
}

/** 세로 영상의 드럼 자리. 드럼은 가로로 긴 자리(가로 영상의 드럼 그림과 같은 비율)에 놓여 폭에 맞추면 화면의 3분의 1쯤만
    찬다. 그래서 악기 크기와 좌우 간격은 그대로 두고 앞뒤 간격만 벌려(1.5배까지) 그림이 높이의 절반쯤 차게 하고,
    가운데에 둔다. 위아래 남는 곳은 바닥이다. 더 벌리면 세트가 흩어져 보인다. */
void layOutPortrait (KitView& view)
{
    constexpr float aspect = 1920.0f / 988.0f;
    constexpr float fill = 0.5f, maxDepth = 1.5f;

    const auto viewWidth = static_cast<float> (view.getWidth());
    const auto viewHeight = static_cast<float> (view.getHeight());
    const auto side = viewWidth * 0.03f;

    const auto contentAt = [&view] (float depth)
    {
        view.setLayoutArea ({ 0.0f, 0.0f, 1000.0f * aspect, 1000.0f * depth }, depth);
        return view.getContentBounds();
    };

    const auto flat = contentAt (1.0f);
    const auto deep = contentAt (2.0f);

    if (flat.isEmpty())
        return;

    // 폭에 맞춘 배율에서 높이가 fill만큼 되는 깊이. 그림 높이는 깊이에 곧게 비례한다.
    const auto fitWidth = (viewWidth - 2.0f * side) / flat.getWidth();
    const auto perDepth = deep.getHeight() - flat.getHeight();
    const auto depth = perDepth > 1.0f ? juce::jlimit (1.0f, maxDepth, 1.0f + (fill * viewHeight / fitWidth - flat.getHeight()) / perDepth) : 1.0f;

    const auto content = contentAt (depth);
    const auto scale = juce::jmin (fitWidth, viewHeight * 0.94f / content.getHeight());
    const auto left = (viewWidth - content.getWidth() * scale) * 0.5f;
    const auto top = (viewHeight - content.getHeight() * scale) * 0.5f;

    view.setLayoutArea ({ left - content.getX() * scale, top - content.getY() * scale, 1000.0f * aspect * scale, 1000.0f * depth * scale }, depth);
}

} // namespace

//==============================================================================
struct VideoExport::Prepared
{
    std::unique_ptr<hvd::Kit> kit;
    KitDocument document;
    std::shared_ptr<const hvd::Mapping> mapping;
    juce::String kitName;

    std::vector<Hit> hits;
    std::vector<KeyMove> keys;                             // 구간이 시작할 때 누르고 있던 키는 0초의 누름으로 들어 있다
    std::vector<Choke> chokes;
    std::vector<Transport> transport;                      // 첫 항목이 0초의 상태
    std::vector<std::unique_ptr<hvd::TrackData>> tracks;   // 못 읽은 곡은 nullptr
    juce::Array<juce::File> trackFiles;                    // tracks와 같은 순서
    bool footswitch = false;
    double length = 0.0;

    SceneFrames::Request scene;                            // 3D 그림에 넘길 타격과 하이햇, 멈춤 (view3d일 때만 채운다)

    std::vector<std::int16_t> audio;                       // 왼쪽, 오른쪽 번갈아
    double worstSyncMs = 0.0;
    double backingSeconds = 0.0;                           // 반주가 흐른 시간 (준비 시간의 무음도 든다)
    float mixPeak = 0.0f;                                  // 섞은 소리의 꼭대기 (맞추기 전)
    float mixGain = 1.0f;                                  // 맞추느라 곱한 값
};

struct VideoExport::Drawing
{
    KitView view;
    std::unique_ptr<SceneFrames> scene;         // 3D 그림. 없으면 view를 그린다
    std::vector<std::uint8_t> sceneFrame;       // 받아 둔 3D 그림 한 장 (kitCanvas와 같은 크기)
    juce::Image canvas;
    juce::Image kitCanvas;          // canvas에서 드럼 그림이 놓이는 부분 (같은 화소를 가리킨다)
    juce::Rectangle<int> stripArea;

    // 악보 영상: 맨 위에 악보
    std::unique_ptr<ScoreView> score;
    juce::Image scoreImage;         // 지금 보이는 줄들 (재생선 없이). 줄이 넘어갈 때만 다시 그린다
    juce::Point<float> scoreOrigin; // 악보의 왼쪽 위가 놓이는 화소
    float scoreScale = 1.0f;
    int scoreRowShown = -1;
    bool portrait = false;
    float scale = 1.0f;         // 드럼 그림을 키우는 배율 (view의 1이 영상의 몇 화소인지)
    std::vector<int> shownAs;
    std::vector<int> acting;
    std::array<bool, hvd::numKeyCodes> held {};
    bool pedalsDirty = true;
    std::size_t nextHit = 0, nextKey = 0, nextChoke = 0, nextTransport = 0;
    Transport state;
    juce::StringArray trackTitles;    // Prepared::tracks와 같은 순서
    juce::String stripShown;          // 지금 아래 줄에 그려져 있는 내용
};

//==============================================================================
VideoExport::VideoExport() : juce::Thread ("video export")
{
}

VideoExport::~VideoExport()
{
    cancel();
}

bool VideoExport::start (const Request& newRequest)
{
    if (isRunning())
        return false;

    request = newRequest;
    request.width = juce::jlimit (320, 3840, request.width) & ~1;
    request.height = juce::jlimit (240, 2160, request.height) & ~1;
    request.framesPerSecond = request.framesPerSecond <= 30 ? 30 : 60;

    error.clear();
    report.clear();
    threadError.clear();
    threadReport.clear();
    drawMilliseconds = 0.0;
    drawingNote.clear();
    drawingError.clear();
    nextFrame = 0;
    totalFrames = juce::jmax (1, static_cast<int> (std::ceil ((request.endSeconds - request.startSeconds) * request.framesPerSecond)));
    allFramesQueued = false;
    queue.clear();

    cancelled.store (false);
    progress.store (0.0f);
    running.store (true);
    stage.store (preparing);

    startThread();
    startTimer (5);
    return true;
}

void VideoExport::cancel()
{
    if (! isRunning())
        return;

    cancelled.store (true);
    stopTimer();
    signalThreadShouldExit();
    queueSignal.notify_all();
    stopThread (20000);

    drawing.reset();
    prepared.reset();
    queue.clear();
    spare.clear();
    stage.store (idle);
    running.store (false);
}

void VideoExport::finish()
{
    stopTimer();
    stopThread (20000);

    if (drawing != nullptr && drawing->scene != nullptr)
        drawingNote << fromUtf8 (drawing->scene->describe());

    drawing.reset();
    prepared.reset();
    queue.clear();
    spare.clear();

    error = drawingError.isNotEmpty() ? drawingError : threadError;
    report = threadReport;
    report << drawingNote << "drawing " << juce::String (drawMilliseconds / juce::jmax (1, totalFrames), 2) << " ms per frame\n";

    stage.store (idle);
    running.store (false);

    if (onFinished != nullptr)
        onFinished();
}

//==============================================================================
void VideoExport::run()
{
    const auto began = juce::Time::getMillisecondCounterHiRes();
    auto made = std::make_unique<Prepared>();
    auto failure = prepare (*made);
    const auto preparedAt = juce::Time::getMillisecondCounterHiRes();

    if (failure.isEmpty() && ! threadShouldExit())
    {
        threadReport << "kit " << (made->kit != nullptr ? juce::String (made->kit->pads.size()) : juce::String ("0")) << " pads, "
                     << "hits " << static_cast<int> (made->hits.size()) << ", chokes " << static_cast<int> (made->chokes.size())
                     << ", keys " << static_cast<int> (made->keys.size()) << ", transport " << static_cast<int> (made->transport.size())
                     << ", tracks " << static_cast<int> (made->tracks.size()) << "\n"
                     << "length " << juce::String (made->length, 2) << " s, footswitch " << (made->footswitch ? "yes" : "no")
                     << ", keymap " << (made->mapping != nullptr ? "read" : "missing") << "\n"
                     << "prepared in " << juce::String ((preparedAt - began) / 1000.0, 2) << " s"
                     << ", track sync within " << juce::String (made->worstSyncMs, 2) << " ms"
                     << ", backing played " << juce::String (made->backingSeconds, 2) << " s\n"
                     << "mix peak " << juce::String (made->mixPeak, 2) << ", lowered by "
                     << juce::String (-juce::Decibels::gainToDecibels (made->mixGain), 1) << " dB\n";

        prepared = std::move (made);
        stage.store (frames);
        failure = encode();

        threadReport << "encoded in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - preparedAt) / 1000.0, 2) << " s\n";
    }

    const auto partial = request.output.getSiblingFile ("~" + request.output.getFileName());

    if (failure.isEmpty() && ! threadShouldExit())
    {
        request.output.deleteFile();

        if (! partial.moveFileTo (request.output))
            failure = ko ("영상 파일을 저장하지 못했습니다: ") + request.output.getFullPathName();
    }
    else
    {
        partial.deleteFile();
    }

    threadError = failure;
    stage.store (done);
}

juce::String VideoExport::prepare (Prepared& p)
{
    p.length = request.endSeconds - request.startSeconds;

    if (! request.logFile.existsAsFile())
        return ko ("연주 로그 파일이 없습니다");

    if (p.length < 0.5)
        return ko ("구간이 너무 짧습니다");

    if (p.length > maxLengthSeconds)
        return ko ("30분을 넘는 구간은 영상으로 만들 수 없습니다");

    //==============================================================================
    // 1. 로그. 줄 순서가 시각 순서와 조금 다를 수 있어 시각으로 다시 줄 세운다.
    struct Line
    {
        double t = 0.0;
        juce::var value;
    };

    std::vector<Line> lines;

    {
        juce::StringArray raw;
        raw.addLines (request.logFile.loadFileAsString());
        lines.reserve (static_cast<std::size_t> (raw.size()));

        for (const auto& text : raw)
        {
            if (text.isEmpty())
                continue;

            // 풋스위치가 있었는지는 파일 어디에서든 페달 키가 보였는지로 안다.
            p.footswitch = p.footswitch || text.contains ("\"key\":\"Pedal");

            juce::var parsed;

            if (juce::JSON::parse (text, parsed).wasOk() && parsed.isObject())
                lines.push_back ({ static_cast<double> (parsed["t"]), parsed });
        }
    }

    // 반주 줄의 시각을 파일 순서로 보고 바로잡는다.
    // - 2026-12-02 전의 로그는 곡을 연 줄(track)을 같은 때 적은 진행 줄(play 등)보다 몇 ms 늦은 시각으로 적었다.
    //   그대로 줄 세우면 곡을 연 것이 재생 뒤로 가 반주가 통째로 빠진다. 바로 다음 반주 줄의 시각으로 당긴다.
    // - version 1의 로그에서 처음 쳐서 파일을 만들 때 적은 상황 줄의 play는 그 전부터 틀어 둔 곡이다. 언제 틀었는지는
    //   없으니, 구간이 더 앞에서 시작하면 그 사이에도 곡이 흘렀다고 보고 거슬러 놓는다(곡의 0초 앞으로는 가지 않는다).
    //   리듬 게임을 시작하며 만든 파일이면 그 판의 진행이 아니라서 두지 않는다.
    //   version 2부터는 파일이 생기기 전의 반주 줄도 그때 시각으로 적혀 있어 짐작하지 않는다.
    {
        const auto isTransport = [] (const juce::String& event)
        {
            return event == "track" || event == "play" || event == "pause" || event == "seek" || event == "speed";
        };

        Line* openedTrack = nullptr;       // 뒤에 반주 줄이 아직 오지 않은 track 줄
        Line* situationTrack = nullptr;
        Line* situationPlay = nullptr;
        enum { beforeStart, inSituation, afterSituation, done } part = beforeStart;

        for (auto& line : lines)
        {
            const auto event = line.value["e"].toString();

            if (isTransport (event))
            {
                if (openedTrack != nullptr)
                    openedTrack->t = std::min (openedTrack->t, line.t);

                openedTrack = event == "track" ? &line : nullptr;
            }

            if (part == beforeStart && event == "start")
            {
                part = static_cast<int> (line.value["version"]) >= 2 ? done : inSituation;
                continue;
            }

            if (part == inSituation)
            {
                if (event == "track")
                    situationTrack = &line;
                else if (event == "play")
                    situationPlay = &line;
                else if (event != "audio" && event != "kit" && event != "keymap" && event != "tempo")
                    part = afterSituation;
            }

            // 상황 줄 뒤에는 그 전에 누른 키가 오고, 그다음이 파일을 만든 줄이다.
            if (part != afterSituation || event == "down" || event == "up")
                continue;

            part = done;

            if (event != "hit" || situationTrack == nullptr || situationPlay == nullptr)
                continue;

            const auto& play = situationPlay->value;
            const auto song = static_cast<double> (play["song"]);
            const auto speed = play.hasProperty ("speed") ? juce::jlimit (0.25, 4.0, static_cast<double> (play["speed"])) : 1.0;
            const auto from = std::max (request.startSeconds, situationPlay->t - std::max (0.0, song) / speed);

            if (from < situationPlay->t)
            {
                if (auto* object = play.getDynamicObject())
                    object->setProperty ("song", song - speed * (situationPlay->t - from));

                situationPlay->t = from;
                situationTrack->t = std::min (situationTrack->t, from);
            }
        }
    }

    std::stable_sort (lines.begin(), lines.end(), [] (const Line& a, const Line& b) { return a.t < b.t; });

    struct RawHit
    {
        double seconds = 0.0;
        juce::String pad;
        float velocity = 1.0f;
    };

    std::vector<RawHit> rawHits, rawChokes;

    // 3D 그림: 어느 발로 밟았는지 가르려고 킥의 키도 본다. 오른발은 로그 전체에서 가장 많이 쓴 킥 키다.
    // 구간이 시작할 때 손이 이미 움직이고 있게 조금 앞에서 친 것부터 넘긴다.
    constexpr auto sceneLeadSeconds = 4.0;
    const auto sceneHitOf = [] (const Line& line, double at)
    {
        const auto key = hvd::keyFromName (line.value["key"].toString().toStdString());
        return hvd::SceneHit { at, line.value["pad"].toString().toStdString(), static_cast<double> (line.value["v"]),
                               key.has_value() ? static_cast<int> (*key) : -1 };
    };

    if (request.view3d)
    {
        std::vector<hvd::SceneHit> all;

        for (const auto& line : lines)
            if (line.value["e"].toString() == "hit")
                all.push_back (sceneHitOf (line, line.t));

        p.scene.rightKickKey = hvd::mostUsedKickKey (all);

        // 관객과 밴드가 탈 박. 악보 영상은 악보의 박, 아니면 구간 둘레에서 친 것으로 찾는다. 못 찾으면 로그의 템포.
        if (request.score != nullptr)
        {
            auto anchors = request.score->tempo.getAnchors();

            for (auto& anchor : anchors)
                anchor.seconds -= request.scoreSecondsAtStart;

            p.scene.beats.setAnchors (std::move (anchors));
            p.scene.beats.beatsPerBar = request.score->beatsPerBar();
        }
        else
        {
            for (const auto margin : { 40.0, 0.0 })
            {
                std::vector<hvd::TempoFitHit> played;

                for (const auto& hit : all)
                    if (hvd::DrumPart part; hit.seconds > request.startSeconds - margin && hit.seconds < request.endSeconds + margin && hvd::drumPartOfPad (hit.pad, part))
                        played.push_back ({ hit.seconds - request.startSeconds, part });

                if (const auto fit = hvd::fitTempo (played); fit.found)
                {
                    p.scene.beats = fit.map;
                    break;
                }
            }

            if (! p.scene.beats.isValid())
            {
                auto bpm = 120.0;

                for (const auto& line : lines)
                    if (line.t <= request.startSeconds && line.value["e"].toString() == "tempo")
                        bpm = juce::jlimit (40.0, 240.0, static_cast<double> (line.value["bpm"]));

                p.scene.beats = hvd::TempoMap (bpm, 0.0);
            }
        }
    }

    juce::StringArray trackPaths;
    juce::String kitFolder, keymapName;
    std::array<bool, hvd::numKeyCodes> held {};
    Transport current;    // seconds는 로그의 시각
    auto inside = false;
    auto sawChokeLines = false;

    const auto trackIndexOf = [&trackPaths] (const juce::String& path)
    {
        if (path.isEmpty() || ! juce::File::isAbsolutePath (path))
            return -1;

        if (const auto index = trackPaths.indexOf (path); index >= 0)
            return index;

        trackPaths.add (path);
        return trackPaths.size() - 1;
    };

    // 구간이 시작하는 순간의 상태를 첫 항목으로 넣는다.
    const auto enter = [&]
    {
        auto first = current;
        first.song = current.songAt (request.startSeconds);
        first.seconds = 0.0;
        p.transport.push_back (first);

        for (std::size_t key = 0; key < held.size(); ++key)
            if (held[key])
                p.keys.push_back ({ 0.0, static_cast<hvd::KeyCode> (key), true });

        inside = true;
    };

    for (const auto& line : lines)
    {
        if (line.t > request.endSeconds)
            break;

        if (! inside && line.t >= request.startSeconds)
            enter();

        const auto& value = line.value;
        const auto event = value["e"].toString();
        const auto at = line.t - request.startSeconds;

        if (event == "hit")
        {
            if (request.view3d && at > -sceneLeadSeconds)
                p.scene.hits.push_back (sceneHitOf (line, at));

            if (inside)
                rawHits.push_back ({ at, value["pad"].toString(), static_cast<float> (static_cast<double> (value["v"])) });
        }
        else if (event == "down" || event == "up")
        {
            if (const auto key = hvd::keyFromName (value["key"].toString().toStdString()); key.has_value() && *key < hvd::numKeyCodes)
            {
                held[*key] = event == "down";

                if (inside)
                    p.keys.push_back ({ at, *key, event == "down" });
            }
        }
        else if (event == "choke")
        {
            sawChokeLines = true;

            if (inside)
                rawChokes.push_back ({ at, value["pad"].toString(), 0.0f });
        }
        else if (event == "kit")
        {
            // 처음 칠 때 적는 상황 줄은 첫 타격보다 조금 늦게 찍힌다. 그래서 구간 안에서 처음 나온 것도 받는다.
            if (! inside || kitFolder.isEmpty())
                kitFolder = value["folder"].toString();
        }
        else if (event == "keymap")
        {
            if (! inside || keymapName.isEmpty())
                keymapName = value["name"].toString();
        }
        else if (event == "track" || event == "play" || event == "pause" || event == "seek" || event == "speed")
        {
            if (event == "track")
            {
                current.track = trackIndexOf (value["file"].toString());
                current.playing = false;
                current.song = 0.0;
            }
            else
            {
                if (value.hasProperty ("song"))
                    current.song = static_cast<double> (value["song"]);

                if (value.hasProperty ("speed"))
                    current.speed = juce::jlimit (0.25f, 4.0f, static_cast<float> (static_cast<double> (value["speed"])));

                if (event == "play")
                    current.playing = true;
                else if (event == "pause")
                    current.playing = false;
            }

            current.seconds = line.t;

            if (inside)
            {
                auto state = current;
                state.seconds = at;
                p.transport.push_back (state);
            }
        }
    }

    if (! inside)
        enter();

    lines.clear();
    progress.store (0.02f);

    if (threadShouldExit())
        return {};

    //==============================================================================
    // 2. 킷과 키 배열. 로그에 적힌 것을 쓰고, 그 파일이 없으면 지금 고른 것을 쓴다.
    const auto kitsFolder = request.dataRoot.getChildFile ("kits");
    auto kitFile = kitsFolder.getChildFile (kitFolder).getChildFile ("kit.json");

    if (kitFolder.isEmpty() || ! kitFile.existsAsFile())
        kitFile = kitsFolder.getChildFile (request.fallbackKit).getChildFile ("kit.json");

    auto loaded = loadKit (kitFile);

    if (loaded.kit == nullptr)
        return ko ("킷을 읽지 못했습니다: ") + loaded.error;

    p.kit = std::move (loaded.kit);
    p.document.load (kitFile);
    p.kitName = fromUtf8 (p.kit->name);

    const auto keymapsFolder = request.dataRoot.getChildFile ("keymaps");
    auto keymapFile = keymapsFolder.getChildFile (keymapName + ".json");

    if (keymapName.isEmpty() || ! keymapFile.existsAsFile())
        keymapFile = keymapsFolder.getChildFile (request.fallbackKeymap + ".json");

    if (const auto keymap = loadKeymap (keymapFile); keymap.ok)
    {
        std::vector<std::string> warnings;
        p.mapping = hvd::resolveMapping (keymap.spec, *p.kit, warnings);
    }

    for (const auto& raw : rawHits)
        if (const auto pad = p.kit->findPad (raw.pad.toStdString()); pad >= 0)
            p.hits.push_back ({ raw.seconds, pad, juce::jlimit (0.0f, 1.0f, raw.velocity) });

    for (const auto& raw : rawChokes)
        if (const auto pad = p.kit->findPad (raw.pad.toStdString()); pad >= 0)
            p.chokes.push_back ({ raw.seconds, pad });

    // 멈춤을 따로 적지 않던 때의 로그는 멈춤 키를 누른 것으로 안다 (마우스로 잡은 것은 알 수 없다).
    if (! sawChokeLines && p.mapping != nullptr)
        for (const auto& key : p.keys)
            if (key.down)
                for (const auto& action : p.mapping->onPress[key.key])
                    if (action.type == hvd::KeyAction::Type::choke)
                        p.chokes.push_back ({ key.seconds, static_cast<int> (action.pad) });

    std::stable_sort (p.chokes.begin(), p.chokes.end(), [] (const Choke& a, const Choke& b) { return a.seconds < b.seconds; });

    if (request.view3d)
    {
        for (const auto& hit : p.scene.hits)
            p.scene.cues.push_back ({ cueKindOf (hit.pad), hit.seconds, hit.velocity });

        for (const auto& choke : p.chokes)
            p.scene.chokes.push_back ({ choke.seconds, p.kit->pads[static_cast<std::size_t> (choke.pad)].id });

        // 하이햇은 페달을 따른다: 누르고 있는 키에 따라 닫힌 하이햇이 어느 패드로 울릴지 본다 (2D 그림과 같다).
        if (const auto hat = p.kit->findPad (hvd::preferredPadOf (hvd::DrumPart::hihat)); hat >= 0 && p.mapping != nullptr)
        {
            std::array<bool, hvd::numKeyCodes> down {};
            auto shown = -1.0;

            const auto follow = [&] (double seconds)
            {
                const auto pad = hvd::padAfterPedals (*p.mapping, down, p.footswitch, static_cast<std::uint16_t> (hat));
                const auto openness = static_cast<double> (hvd::hihatOpenness (p.kit->pads[pad].id));

                if (openness != shown)
                    p.scene.hatMoves.push_back ({ seconds, openness });

                shown = openness;
            };

            follow (-sceneLeadSeconds);

            for (const auto& move : p.keys)
            {
                down[move.key] = move.down;
                follow (move.seconds);
            }
        }
    }

    progress.store (0.05f);

    if (threadShouldExit())
        return {};

    //==============================================================================
    // 3. 반주. 못 읽는 곡(옮겼거나 지운 파일)은 빼고 드럼만 낸다.
    for (int index = 0; index < trackPaths.size(); ++index)
    {
        const juce::File logged (trackPaths[index]);
        p.trackFiles.add (logged);

        // 로그에는 앞서 틀었던 곡도 있다. 이 구간에서 튼 곡만 읽는다.
        // 로그에 적힌 자리에 없는 드럼 뺀 반주(반주 폴더를 옮김)는 부른 쪽이 지금 자리를 알려 준다.
        const auto used = std::any_of (p.transport.begin(), p.transport.end(), [index] (const Transport& state) { return state.track == index; });
        const auto file = used && request.locateTrack != nullptr ? request.locateTrack (logged) : logged;
        juce::String trackError;
        p.tracks.push_back (used ? readTrackData (file, maxTrackSeconds, trackError) : nullptr);

        if (threadShouldExit())
            return {};
    }

    progress.store (0.10f);

    //==============================================================================
    // 4. 소리. 연주할 때의 길(AudioHost::processChunk)과 같다: 드럼 × 전체 음량 → 리미터 → + 반주.
    // 마지막의 부드럽게 누르기(softClip) 대신, 다 만든 뒤 꼭대기를 보고 전체를 낮춘다.
    const auto total = static_cast<std::int64_t> (std::ceil (p.length * audioRate));
    p.audio.assign (static_cast<std::size_t> (total) * 2, 0);

    auto engine = std::make_unique<hvd::Engine>();
    engine->prepare (audioRate);
    engine->setSmoothLayerSteps (request.smoothLayers);
    engine->setFxSettings (p.document.getFx());

    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::setKit;
        command.kit = p.kit.get();
        engine->postFromControl (command);
    }

    hvd::PeakLimiter limiter;
    limiter.prepare (audioRate);

    auto player = std::make_unique<hvd::TrackPlayer>();
    player->prepare (audioRate);
    player->setGain (request.trackGain);

    // 반주기는 옮겨 가라고 한 자리와 실제로 소리가 나기 시작하는 자리가 조금 다르다 (속도 바꾸기의 창).
    // 같은 곡과 속도로 잠깐 돌려 그 차이를 재고, 옮길 때 그만큼 빼 준다.
    std::map<std::pair<const hvd::TrackData*, float>, double> seekOffsets;

    const auto seekOffsetOf = [&seekOffsets] (const hvd::TrackData* data, float speed)
    {
        const auto key = std::make_pair (data, speed);

        if (const auto found = seekOffsets.find (key); found != seekOffsets.end())
            return found->second;

        auto probe = std::make_unique<hvd::TrackPlayer>();
        probe->prepare (audioRate);
        probe->setTrack (data);
        probe->setSpeed (speed);

        const auto from = juce::jmin (5.0, data->seconds() * 0.5);
        probe->seekWithLeadIn (from);
        probe->setPlaying (true);

        std::array<float, audioBlock> left {}, right {};
        auto rendered = 0;
        auto offset = 0.0;

        for (int i = 0; i < 16; ++i)
        {
            probe->render (left.data(), right.data(), audioBlock);

            if (i >= 8)
                offset = probe->getRenderStartPosition() - (from + static_cast<double> (speed) * rendered / audioRate);

            rendered += audioBlock;
        }

        seekOffsets[key] = offset;
        return offset;
    };

    auto currentTrack = -2;
    Transport state;
    std::int64_t stateSample = 0;
    auto blocksSinceChange = 0;

    const auto apply = [&] (const Transport& next, std::int64_t at)
    {
        state = next;
        stateSample = at;
        blocksSinceChange = 0;

        const auto* data = next.track >= 0 && next.track < static_cast<int> (p.tracks.size())
                               ? p.tracks[static_cast<std::size_t> (next.track)].get() : nullptr;

        if (next.track != currentTrack)
        {
            player->setTrack (data);
            currentTrack = next.track;
        }

        if (data == nullptr || data->frames() < 4)
        {
            player->setPlaying (false);
            return;
        }

        player->setSpeed (next.speed);
        player->seekWithLeadIn (next.song - seekOffsetOf (data, player->getSpeed()));
        player->setPlaying (next.playing);
    };

    std::array<float, audioBlock> left {}, right {};
    std::size_t nextHit = 0, nextChoke = 0, nextTransport = 0;

    for (std::int64_t position = 0; position < total;)
    {
        if (threadShouldExit())
            return {};

        // 이 자리에서 바뀌는 것: 반주의 진행, 멈춤
        while (nextTransport < p.transport.size() && sampleOf (p.transport[nextTransport].seconds) <= position)
            apply (p.transport[nextTransport++], position);

        while (nextChoke < p.chokes.size() && sampleOf (p.chokes[nextChoke].seconds) <= position)
        {
            hvd::EngineCommand command;
            command.type = hvd::EngineCommand::Type::chokePad;
            command.pad = static_cast<std::uint16_t> (p.chokes[nextChoke++].pad);
            engine->postFromControl (command);
        }

        // 다음에 바뀌는 자리까지만 낸다. 타격은 엔진이 샘플 자리에 맞춰 넣으므로 조각을 나누지 않아도 된다.
        auto count = std::min<std::int64_t> (audioBlock, total - position);

        if (nextTransport < p.transport.size())
            count = std::min (count, std::max<std::int64_t> (1, sampleOf (p.transport[nextTransport].seconds) - position));

        if (nextChoke < p.chokes.size())
            count = std::min (count, std::max<std::int64_t> (1, sampleOf (p.chokes[nextChoke].seconds) - position));

        while (nextHit < p.hits.size() && sampleOf (p.hits[nextHit].seconds) < position + count)
        {
            const auto& hit = p.hits[nextHit++];

            hvd::EngineCommand command;
            command.type = hvd::EngineCommand::Type::hitAt;
            command.pad = static_cast<std::uint16_t> (hit.pad);
            command.velocity = hit.velocity;
            command.time = static_cast<std::uint64_t> (std::max (position, sampleOf (hit.seconds)));
            command.origin.source = hvd::HitSource::replay;
            engine->postFromControl (command);
        }

        const auto frames = static_cast<int> (count);
        std::fill_n (left.data(), frames, 0.0f);
        std::fill_n (right.data(), frames, 0.0f);

        float* const drums[] = { left.data(), right.data() };
        engine->render (drums, 2, frames);

        for (int i = 0; i < frames; ++i)
        {
            left[static_cast<std::size_t> (i)] *= request.masterGain;
            right[static_cast<std::size_t> (i)] *= request.masterGain;
        }

        limiter.process (left.data(), right.data(), frames);
        player->render (left.data(), right.data(), frames);

        if (state.playing && player->wasRenderActive())
            p.backingSeconds += static_cast<double> (frames) / audioRate;

        // 반주가 로그의 자리에 놓였는지 (도구의 보고서에 적는다). 옮긴 직후와 곡 끝은 빼고 본다.
        if (state.playing && player->wasRenderActive() && ++blocksSinceChange > 12)
        {
            const auto expected = state.songAt (state.seconds + static_cast<double> (position - stateSample) / audioRate);
            const auto actual = player->getRenderStartPosition();

            if (actual > 0.5 && actual < player->getLength() - 1.0)
                p.worstSyncMs = std::max (p.worstSyncMs, std::abs (actual - expected) * 1000.0);
        }

        auto* target = p.audio.data() + static_cast<std::size_t> (position) * 2;

        for (int i = 0; i < frames; ++i)
        {
            const auto l = left[static_cast<std::size_t> (i)];
            const auto r = right[static_cast<std::size_t> (i)];
            p.mixPeak = std::max ({ p.mixPeak, std::abs (l), std::abs (r) });
            target[i * 2] = static_cast<std::int16_t> (std::lround (juce::jlimit (-1.0f, 1.0f, l * mixHeadroom) * 32767.0f));
            target[i * 2 + 1] = static_cast<std::int16_t> (std::lround (juce::jlimit (-1.0f, 1.0f, r * mixHeadroom) * 32767.0f));
        }

        position += count;
        progress.store (0.10f + (preparedProgress - 0.10f) * static_cast<float> (position) / static_cast<float> (total));
    }

    // 꼭대기가 천장을 넘으면 전체를 그만큼 낮춘다. 넘지 않으면 그대로다.
    p.mixGain = p.mixPeak > mixCeiling ? mixCeiling / p.mixPeak : 1.0f;

    {
        const auto scale = p.mixGain / mixHeadroom;

        for (auto& sample : p.audio)
            sample = static_cast<std::int16_t> (juce::jlimit (-32767.0f, 32767.0f, std::round (static_cast<float> (sample) * scale)));
    }

    // 끝은 뚝 끊기지 않게 0.25초에 걸쳐 줄인다.
    const auto fade = std::min<std::int64_t> (total, static_cast<std::int64_t> (0.25 * audioRate));

    for (std::int64_t i = 0; i < fade; ++i)
    {
        const auto gain = static_cast<float> (fade - i) / static_cast<float> (fade);
        auto* frame = p.audio.data() + static_cast<std::size_t> (total - fade + i) * 2;
        frame[0] = static_cast<std::int16_t> (std::lround (static_cast<float> (frame[0]) * gain));
        frame[1] = static_cast<std::int16_t> (std::lround (static_cast<float> (frame[1]) * gain));
    }

    // 엔진과 반주기는 킷과 곡을 가리키고 있으므로 그것들보다 먼저 없앤다.
    player.reset();
    engine.reset();
    return {};
}

juce::String VideoExport::encode()
{
    const auto& p = *prepared;
    const auto partial = request.output.getSiblingFile ("~" + request.output.getFileName());
    partial.getParentDirectory().createDirectory();
    partial.deleteFile();

    Mp4Writer::Settings settings;
    settings.width = request.width;
    settings.height = request.height;
    settings.framesPerSecond = request.framesPerSecond;
    // 1080p 60프레임에 8Mbps (1분에 60MB쯤). 그림이 거의 멈춰 있어 이 정도면 글자와 테두리가 깨끗하다.
    // 3D 그림은 결이 촘촘하고 움직이는 것이 번져 있어 12Mbps.
    settings.videoBitsPerSecond = juce::roundToInt ((request.view3d ? 12.0e6 : 8.0e6) * (request.width * request.height) / (1920.0 * 1080.0)
                                                    * (request.framesPerSecond >= 60 ? 1.0 : 0.7));
    settings.audioSampleRate = static_cast<int> (audioRate);

    Mp4Writer writer;

    if (const auto failure = writer.open (partial.getFullPathName().toWideCharPointer(), settings); ! failure.empty())
        return ko ("영상 파일을 만들지 못했습니다: ") + juce::String (failure);

    threadReport << "encoder " << (writer.isUsingHardware() ? "hardware allowed" : "software") << ", "
                 << request.width << "x" << request.height << " at " << request.framesPerSecond << " fps\n";

    const auto totalAudio = static_cast<std::int64_t> (p.audio.size() / 2);
    std::int64_t audioWritten = 0;
    auto written = 0;
    std::string failure;

    while (failure.empty())
    {
        std::vector<std::uint8_t> frame;

        {
            std::unique_lock lock (queueLock);
            queueSignal.wait_for (lock, std::chrono::milliseconds (50), [this] { return ! queue.empty() || allFramesQueued || threadShouldExit(); });

            if (threadShouldExit())
                break;

            if (queue.empty())
            {
                if (allFramesQueued)
                    break;

                continue;
            }

            frame = std::move (queue.front());
            queue.pop_front();
        }

        failure = writer.writeFrame (frame.data(), request.width * 4);
        ++written;

        // 이 프레임 동안의 소리
        if (failure.empty())
        {
            const auto until = std::min (totalAudio, static_cast<std::int64_t> (written) * static_cast<std::int64_t> (audioRate) / request.framesPerSecond);

            if (until > audioWritten)
            {
                failure = writer.writeAudio (p.audio.data() + static_cast<std::size_t> (audioWritten) * 2, static_cast<int> (until - audioWritten));
                audioWritten = until;
            }
        }

        {
            const std::scoped_lock lock (queueLock);
            spare.push_back (std::move (frame));
        }

        const auto before = request.view3d ? preparedProgress + sceneProgress : preparedProgress;
        progress.store (before + (1.0f - before) * static_cast<float> (written) / static_cast<float> (juce::jmax (1, totalFrames)));
    }

    if (failure.empty() && ! threadShouldExit() && audioWritten < totalAudio)
        failure = writer.writeAudio (p.audio.data() + static_cast<std::size_t> (audioWritten) * 2, static_cast<int> (totalAudio - audioWritten));

    const auto closing = writer.close();

    if (failure.empty())
        failure = closing;

    threadReport << "frames " << written << " of " << totalFrames << "\n";
    return failure.empty() ? juce::String() : ko ("영상을 쓰다가 실패했습니다: ") + juce::String (failure);
}

//==============================================================================
void VideoExport::timerCallback()
{
    const auto now = stage.load();

    if (now == done)
    {
        finish();
        return;
    }

    if (now != frames || nextFrame >= totalFrames)
        return;

    if (drawing == nullptr)
        beginDrawing();

    const auto began = juce::Time::getMillisecondCounterHiRes();

    while (nextFrame < totalFrames)
    {
        {
            const std::scoped_lock lock (queueLock);

            if (static_cast<int> (queue.size()) >= maxQueuedFrames)
                break;
        }

        if (drawing->scene != nullptr && ! takeSceneFrame())
            break;

        drawFrame (nextFrame++);

        if (juce::Time::getMillisecondCounterHiRes() - began > drawBudgetMs)
            break;
    }

    drawMilliseconds += juce::Time::getMillisecondCounterHiRes() - began;

    if (nextFrame >= totalFrames)
    {
        {
            const std::scoped_lock lock (queueLock);
            allFramesQueued = true;
        }

        queueSignal.notify_all();
    }
}

void VideoExport::beginDrawing()
{
    const auto& p = *prepared;
    drawing = std::make_unique<Drawing>();
    auto& d = *drawing;

    // 위는 드럼 그림, 아래는 곡 이름과 진행. 가로 영상은 한 줄, 세로 영상은 두 줄(곡 이름 / 진행 막대와 시간).
    d.portrait = request.height > request.width;

    // 드럼 그림은 연주 화면만 한 크기(가로 영상은 높이 720, 세로 영상은 폭 540)로 놓고 화면 배율처럼 키워 그린다.
    // 이름표, 키, 테두리가 악기와 함께 커져 작은 화면에서도 읽힌다. 그림을 그 화소 크기로 그리도록 폭과 높이가
    // 배율로 나눠떨어지게 잡고, 남는 것은 아래 줄에 준다.
    // 작은 영상은 화면 크기 그대로 그린다.
    const auto width = static_cast<float> (request.width);
    const auto wanted = d.portrait ? width / 540.0f : static_cast<float> (request.height) / 720.0f;
    const auto unitsWide = juce::jmax (1, juce::roundToInt (width / juce::jmax (1.0f, wanted)));
    d.scale = width / static_cast<float> (unitsWide);

    // 악보 영상: 맨 위에 악보를 놓고 드럼 그림은 그 아래의 남는 자리에 놓는다.
    // 악보는 화면에서처럼 놓은 뒤(오선의 줄 사이 10) 줄들이 화면 높이의 정한 몫을 차지하게 키워 그린다.
    // 가로 영상은 네 마디씩 두 줄(높이의 3분의 1), 세로 영상은 폭이 좁아 두 마디씩 세 줄(높이의 30%).
    auto scoreHeight = 0;

    if (request.score != nullptr && request.showScore)
    {
        constexpr float padding = 8.0f;    // 악보 둘레의 여백 (키우기 전)
        const auto barsPerRow = d.portrait ? 2 : 4;
        const auto rows = d.portrait ? 3 : 2;
        const auto share = d.portrait ? 0.30f : 0.33f;

        const auto fullRow = static_cast<float> (ScoreView::rowHeightFor (100000, barsPerRow));
        d.scoreScale = juce::jmax (1.0f, share * static_cast<float> (request.height) / (static_cast<float> (rows) * fullRow));

        const auto unitsAcross = juce::roundToInt (width / d.scoreScale - 2.0f * padding);
        const auto unitsDown = rows * ScoreView::rowHeightFor (unitsAcross, barsPerRow);

        d.score = std::make_unique<ScoreView>();
        d.score->setBufferedToImage (false);
        d.score->setBarsPerRow (barsPerRow);
        d.score->setFixedRows (rows);
        d.score->setSize (unitsAcross, unitsDown);
        d.score->setScore (request.score.get(), 1);

        scoreHeight = (juce::roundToInt ((static_cast<float> (unitsDown) + 2.0f * padding) * d.scoreScale) + 1) & ~1;
        d.scoreOrigin = { padding * d.scoreScale, padding * d.scoreScale };
        d.scoreImage = juce::Image (juce::Image::ARGB, request.width, scoreHeight, true);
    }

    const auto unitsWanted = juce::roundToInt ((static_cast<float> (request.height) * (1.0f - 0.085f) - static_cast<float> (scoreHeight)) / d.scale);
    auto unitsHigh = unitsWanted;

    for (int step = 0; step < 16; ++step)
    {
        const auto candidate = unitsWanted + (step % 2 == 0 ? -step / 2 : step / 2 + 1);    // 0, +1, -1, +2, -2 ...
        const auto pixels = static_cast<float> (candidate) * d.scale;

        if (std::abs (pixels - std::round (pixels)) < 0.01f)
        {
            unitsHigh = candidate;
            break;
        }
    }

    const auto viewPixels = juce::jmin (request.height - scoreHeight - 2, juce::roundToInt (static_cast<float> (unitsHigh) * d.scale));
    d.stripArea = { 0, scoreHeight + viewPixels, request.width, request.height - scoreHeight - viewPixels };

    d.view.setShowingLabels (request.showLabels);
    d.view.setBackdrop (ui::theme().video.background);    // 영상의 색은 무대 2 전 그대로
    d.view.setSize (unitsWide, unitsHigh);

    auto built = kitlayout::buildItems (*p.kit, p.mapping.get(), p.document);
    d.shownAs = std::move (built.shownAs);
    d.view.setItems (std::move (built.items));

    if (d.portrait)
        layOutPortrait (d.view);

    if (request.view3d)
    {
        beginScene (request.width, viewPixels);
    }
    else
    {
        const auto content = d.view.getContentBounds().getIntersection (d.view.getLocalBounds().toFloat());
        drawingNote = "kit drawn at " + juce::String (d.scale, 2) + "x, filling "
                    + juce::String (juce::roundToInt (100.0f * content.getHeight() / static_cast<float> (unitsHigh))) + "% of its height\n";
    }

    d.canvas = juce::Image (juce::Image::ARGB, request.width, request.height, true);
    d.kitCanvas = d.canvas.getClippedImage ({ 0, scoreHeight, request.width, viewPixels });

    {
        juce::Graphics g (d.canvas);
        g.fillAll (ui::theme().video.background);
    }

    if (d.score != nullptr)
        drawingNote << "score drawn at " << juce::String (d.scoreScale, 2) << "x, " << scoreHeight << " of " << request.height << " rows of pixels\n";

    d.state = p.transport.front();
    d.nextTransport = 1;

    // 곡 이름. 드럼 뺀 반주는 파일 이름이 16진수라 부른 쪽이 원곡의 이름을 알려 준다.
    for (const auto& file : p.trackFiles)
        d.trackTitles.add (request.trackTitle != nullptr ? request.trackTitle (file) : file.getFileNameWithoutExtension());
}

void VideoExport::beginScene (int width, int height)
{
    auto scene = prepared->scene;
    scene.settings.width = width;
    scene.settings.height = height;
    scene.settings.framesPerSecond = request.framesPerSecond;
    scene.numFrames = totalFrames;
    drawing->scene = std::make_unique<SceneFrames> (std::move (scene));
}

/** 다음 3D 그림을 받아 둔다. 아직이면 false. 그리지 못하게 됐으면 영상 만들기를 그만둔다. */
bool VideoExport::takeSceneFrame()
{
    auto& scene = *drawing->scene;

    if (scene.take (drawing->sceneFrame))
        return true;

    if (nextFrame == 0)
        progress.store (preparedProgress + sceneProgress * scene.getPreparation());

    if (const auto failure = scene.getError(); ! failure.empty() && drawingError.isEmpty())
    {
        drawingError = ko ("3D 그림을 그리지 못했습니다: ") + fromUtf8 (failure);
        signalThreadShouldExit();
        queueSignal.notify_all();
    }

    return false;
}

/** 드럼 세트 그림: 이 시각까지 일어난 일을 보인다. */
void VideoExport::drawKit (double seconds)
{
    const auto& p = *prepared;
    auto& d = *drawing;

    // 1. 페달: 누르고 있는 키에 따라 하이햇의 모양과 이름이 바뀐다. 타격을 밝히기 전에 정해 둔다 (연주 화면과 같은 순서).
    while (d.nextKey < p.keys.size() && p.keys[d.nextKey].seconds <= seconds)
    {
        const auto& move = p.keys[d.nextKey++];
        d.held[move.key] = move.down;
        d.pedalsDirty = true;
    }

    if (d.pedalsDirty)
    {
        d.acting.clear();

        for (const auto& item : d.view.getItems())
            d.acting.push_back (item.fixed || p.mapping == nullptr || item.pad < 0
                                    ? item.pad
                                    : static_cast<int> (hvd::padAfterPedals (*p.mapping, d.held, p.footswitch, static_cast<std::uint16_t> (item.pad))));

        d.view.setActingPads (d.acting);
        d.pedalsDirty = false;
    }

    // 2. 친 자리를 밝히고, 잡은 심벌은 멈춘다.
    while (d.nextHit < p.hits.size() && p.hits[d.nextHit].seconds <= seconds)
    {
        const auto& hit = p.hits[d.nextHit++];
        const auto shown = static_cast<std::size_t> (hit.pad) < d.shownAs.size() ? d.shownAs[static_cast<std::size_t> (hit.pad)] : hit.pad;
        d.view.flash (shown, 0.35f + 0.65f * hit.velocity);
    }

    while (d.nextChoke < p.chokes.size() && p.chokes[d.nextChoke].seconds <= seconds)
        d.view.damp (p.chokes[d.nextChoke++].pad);

    // 3. 번쩍임과 흔들림은 1/60초씩 나아간다.
    for (int step = 0; step < 60 / request.framesPerSecond; ++step)
        d.view.fade();

    d.view.renderTo (d.kitCanvas, d.scale);
}

void VideoExport::drawFrame (int frame)
{
    const auto& p = *prepared;
    auto& d = *drawing;
    const auto& t = ui::theme();

    // 프레임이 보이는 시간의 가운데까지 일어난 일을 그린다.
    const auto seconds = (static_cast<double> (frame) + 0.5) / request.framesPerSecond;

    if (d.scene != nullptr)
    {
        // 3D: 이 프레임은 이미 그려져 있다.
        const juce::Image::BitmapData target (d.kitCanvas, juce::Image::BitmapData::writeOnly);
        const auto rowBytes = static_cast<std::size_t> (target.width) * 4;

        for (int y = 0; y < target.height; ++y)
            std::memcpy (target.getLinePointer (y), d.sceneFrame.data() + static_cast<std::size_t> (y) * rowBytes, rowBytes);

        d.scene->giveBack (std::move (d.sceneFrame));
    }
    else
    {
        drawKit (seconds);
    }

    // 악보: 지금 줄이 맨 위에 오게 넘기고 재생선을 그린다. 줄들은 넘어갈 때만 다시 그려 두고, 프레임마다 그 그림에 재생선만 얹는다.
    if (d.score != nullptr)
    {
        d.score->setPlayhead (request.score->tickOfSeconds (request.scoreSecondsAtStart + seconds), true);

        if (d.score->getFirstRow() != d.scoreRowShown)
        {
            d.scoreRowShown = d.score->getFirstRow();

            juce::Graphics g (d.scoreImage);
            g.fillAll (t.video.background);
            g.setColour (t.video.scoreBack);
            g.fillRoundedRectangle (d.scoreImage.getBounds().toFloat().reduced (d.scoreOrigin.x * 0.5f, d.scoreOrigin.y * 0.5f), t.panelRadius * d.scoreScale);
            g.addTransform (juce::AffineTransform::scale (d.scoreScale).translated (d.scoreOrigin));
            d.score->paint (g);
        }

        juce::Graphics g (d.canvas);
        g.drawImageAt (d.scoreImage, 0, 0);

        if (juce::Rectangle<float> line; d.score->getPlayheadArea (line))
        {
            const auto x = line.getCentreX() * d.scoreScale + d.scoreOrigin.x;
            const auto top = line.getY() * d.scoreScale + d.scoreOrigin.y;
            const auto bottom = line.getBottom() * d.scoreScale + d.scoreOrigin.y;
            const auto half = 1.2f * d.scoreScale;

            g.setColour (t.video.playhead);
            g.fillRect (juce::Rectangle<float> (x - half, top + 6.0f * d.scoreScale, 2.0f * half, bottom - top - 6.0f * d.scoreScale));

            juce::Path head;
            head.addTriangle (x - 5.0f * d.scoreScale, top, x + 5.0f * d.scoreScale, top, x, top + 7.0f * d.scoreScale);
            g.fillPath (head);
        }
    }

    // 아래 줄: 곡 이름, 진행 막대, 시간. 달라졌을 때만 다시 그린다.
    while (d.nextTransport < p.transport.size() && p.transport[d.nextTransport].seconds <= seconds)
        d.state = p.transport[d.nextTransport++];

    const auto* track = d.state.track >= 0 && d.state.track < static_cast<int> (p.tracks.size())
                            ? p.tracks[static_cast<std::size_t> (d.state.track)].get() : nullptr;

    juce::String title, time;
    auto fraction = 0.0;

    if (track != nullptr)
    {
        const auto length = track->seconds();
        const auto song = juce::jlimit (0.0, length, d.state.songAt (seconds));
        title = d.trackTitles[d.state.track];
        time = ui::formatMinutes (song) + " / " + ui::formatMinutes (length);
        fraction = length > 0.0 ? song / length : 0.0;
    }
    else
    {
        title = p.kitName;
        time = ui::formatMinutes (seconds) + " / " + ui::formatMinutes (p.length);
        fraction = seconds / p.length;
    }

    const auto rowHeight = static_cast<float> (d.stripArea.getHeight()) * (d.portrait ? 0.5f : 1.0f);
    const auto margin = juce::roundToInt (rowHeight * 0.5f);
    const auto titleFont = ui::fontOfHeight (rowHeight * (d.portrait ? 0.46f : 0.30f));
    const auto timeFont = ui::fontOfHeight (rowHeight * (d.portrait ? 0.38f : 0.26f));
    const auto timeWidth = juce::GlyphArrangement::getStringWidthInt (timeFont, "00:00 / 00:00") + 2;
    const auto barHeight = juce::jmax (4, juce::roundToInt (rowHeight * 0.07f));

    auto row = d.stripArea.reduced (margin, 0);
    juce::Rectangle<int> titleArea, timeArea, barArea;

    if (d.portrait)
    {
        // 윗줄: 곡 이름. 아랫줄: 진행 막대와 시간.
        titleArea = row.removeFromTop (row.getHeight() / 2);
        timeArea = row.removeFromRight (timeWidth);
        row.removeFromRight (margin);
        barArea = row.withSizeKeepingCentre (juce::jmax (8, row.getWidth()), barHeight);
    }
    else
    {
        const auto titleWidth = juce::jmin (juce::roundToInt (static_cast<float> (request.width) * 0.38f),
                                            juce::GlyphArrangement::getStringWidthInt (titleFont, title) + 2);
        titleArea = row.removeFromLeft (titleWidth);
        timeArea = row.removeFromRight (timeWidth);
        barArea = row.reduced (margin, 0).withSizeKeepingCentre (juce::jmax (8, row.getWidth() - margin * 2), barHeight);
    }

    const auto filled = juce::roundToInt (static_cast<double> (barArea.getWidth()) * juce::jlimit (0.0, 1.0, fraction));

    if (const auto shown = title + "|" + time + "|" + juce::String (filled); shown != d.stripShown)
    {
        d.stripShown = shown;

        juce::Graphics g (d.canvas);
        g.reduceClipRegion (d.stripArea);
        g.fillAll (t.video.background);

        g.setColour (t.video.title);
        g.setFont (titleFont);
        g.drawText (title, titleArea, juce::Justification::centredLeft, true);

        g.setColour (t.video.time);
        g.setFont (timeFont);
        g.drawText (time, timeArea, juce::Justification::centredRight, false);

        const auto radius = static_cast<float> (barHeight) * 0.5f;
        g.setColour (t.video.barTrack);
        g.fillRoundedRectangle (barArea.toFloat(), radius);
        g.setColour (t.video.barFill);
        g.fillRoundedRectangle (barArea.withWidth (juce::jmax (barHeight, filled)).toFloat(), radius);
    }

    // 화소를 복사해 인코딩 스레드로 넘긴다.
    std::vector<std::uint8_t> pixels;

    {
        const std::scoped_lock lock (queueLock);

        if (! spare.empty())
        {
            pixels = std::move (spare.back());
            spare.pop_back();
        }
    }

    const auto rowBytes = static_cast<std::size_t> (request.width) * 4;
    pixels.resize (rowBytes * static_cast<std::size_t> (request.height));

    {
        const juce::Image::BitmapData bits (d.canvas, juce::Image::BitmapData::readOnly);

        for (int y = 0; y < request.height; ++y)
            std::memcpy (pixels.data() + static_cast<std::size_t> (y) * rowBytes, bits.getLinePointer (y), rowBytes);
    }

    {
        const std::scoped_lock lock (queueLock);
        queue.push_back (std::move (pixels));
    }

    queueSignal.notify_one();
}
