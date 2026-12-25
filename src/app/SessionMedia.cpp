// Session의 반주, 드럼 빼기, 영상, 녹음, 연주 기록 (Session.h).

#include "Session.h"

#include <utility>

#include "BackingLibrary.h"
#include "MusicFile.h"
#include "Text.h"
#include "VideoExport.h"

namespace
{

constexpr double maxTrackSeconds = 20.0 * 60.0;

} // namespace

juce::String Session::loadTrack (const juce::File& file)
{
    // 드럼을 빼고 틀기로 했으면 그 곡의 드럼 뺀 반주를 연다. 반주 파일을 바로 열라고 한 것은 그대로 연다.
    const auto isSong = backings.getOriginalFile (file) == file;
    const auto backing = drumless && isSong ? backings.getBackingFile (file) : juce::File();
    drumlessProblem.clear();

    // 곡을 새로 열면 자동연주는 그만둔다. 그 곡에 이어진 악보가 있으면 고른다.
    endScoreAutoplay();

    if (backing != juce::File() && setTrackFrom (backing, false).isEmpty())
    {
        useScoreOfSong();
        return {};
    }

    if (const auto error = setTrackFrom (file, false); error.isNotEmpty())
        return error;

    useScoreOfSong();

    // 아직 없으면 원곡을 틀어 두고 만든다. 다 되면 poll()이 바꿔 튼다.
    if (drumless && isSong)
        startMakingBacking (file);

    return {};
}

juce::String Session::setTrackFrom (const juce::File& file, bool keepPlace)
{
    juce::String error;
    auto data = readTrackData (file, maxTrackSeconds, error);

    if (data == nullptr)
        return error;

    // 진행 막대에 그릴 파형. 곡을 한 번 훑는다 (4분짜리 곡에 12ms쯤). 아래에서 자리를 잇기 전에 만들어 둔다.
    auto waveform = std::make_shared<const hvd::TrackWaveform> (hvd::makeTrackWaveform (*data));

    // 읽는 동안에도 앞의 곡은 흐른다. 바꾸는 순간의 자리에서 잇는다.
    const auto position = track.getPosition();
    const auto loopStart = track.getLoopStart(), loopEnd = track.getLoopEnd();
    const auto loopOn = track.isLoopEnabled();

    if (! keepPlace)
    {
        track.setPlaying (false);
        track.setLoop (0.0, 0.0, false);
    }

    if (! track.setTrack (data.get()))
        return ko ("반주를 바꾸지 못했습니다. 잠시 뒤에 다시 해 보세요.");

    // 재생기는 곡을 바꾼 뒤에 이 이동을 쓴다 (재생 중이면 앞의 곡을 10ms 줄이고 나서).
    if (keepPlace)
    {
        track.setLoop (loopStart, loopEnd, loopOn);
        track.seek (position);
    }

    ownedTracks.emplace_back (data.release());
    trackFile = file;
    trackWaveform = std::move (waveform);
    sendChangeMessage();
    return {};
}

void Session::setDrumless (bool shouldBeDrumless)
{
    drumless = shouldBeDrumless;
    setSetting ("drumless", drumless);
    drumlessProblem.clear();

    if (const auto song = getSongFile(); song != juce::File())
    {
        if (! drumless)
        {
            // 이 곡의 반주를 만들고 있었으면 그만둔다.
            if (const auto progress = backings.getProgress(); progress.running && progress.song == song)
                backings.cancel();

            if (isTrackDrumless())
                drumlessProblem = setTrackFrom (song, true);    // 원곡이 없어졌으면 반주를 그대로 튼다
        }
        else if (! isTrackDrumless())
        {
            if (const auto backing = backings.getBackingFile (song); backing != juce::File())
                drumlessProblem = setTrackFrom (backing, true);
            else
                startMakingBacking (song);
        }
    }

    sendChangeMessage();
}

void Session::startMakingBacking (const juce::File& song)
{
    if (! backings.isSeparatorInstalled())
    {
        drumlessProblem = ko ("드럼 분리 도구가 없습니다");
        return;
    }

    backings.makeBacking (song);    // 다른 곡을 만들고 있으면 받지 않는다. 그 곡이 끝날 때 backingMade()가 이어서 맡긴다
}

void Session::backingMade (const juce::File& song, const juce::String& error)
{
    const auto current = getSongFile();

    if (error.isNotEmpty())
    {
        if (song == current)
            drumlessProblem = error;
    }
    else if (drumless && trackFile == song)    // 아직 그 곡을 원곡으로 틀고 있다
    {
        drumlessProblem = setTrackFrom (backings.getBackingFile (song), true);
    }

    // 만드는 사이에 다른 곡을 열었으면 그 곡의 반주를 이어서 만든다.
    if (drumless && current != juce::File() && current != song && trackFile == current && backings.getBackingFile (current) == juce::File())
        startMakingBacking (current);

    sendChangeMessage();
}

VideoExport::Request Session::makeVideoRequest (const juce::String& title, const juce::File& output)
{
    VideoExport::Request request;
    request.dataRoot = dataRoot;
    request.fallbackKit = getKitFolderName();
    request.fallbackKeymap = getKeymapName();
    request.masterGain = audio.getMasterGain();
    request.trackGain = track.getGain();
    request.smoothLayers = static_cast<bool> (getSetting ("smoothLayers", true));
    request.showLabels = static_cast<bool> (getSetting ("kitLabels", true));
    request.trackTitle = [this] (const juce::File& file) { return backings.getOriginalFile (file).getFileNameWithoutExtension(); };

    // 반주는 영상을 준비하는 스레드가 찾는다. 세션을 붙잡지 않게 폴더만 넘긴다.
    request.locateTrack = [folder = backings.getFolder()] (const juce::File& file) { return BackingLibrary::locateIn (folder, file); };

    // 세로 영상(쇼츠용): 1080 x 1920
    if (static_cast<bool> (getSetting ("videoPortrait", false)))
    {
        request.width = 1080;
        request.height = 1920;
    }

    request.view3d = static_cast<bool> (getSetting ("video3d", false));

    // 파일 이름: "곡 이름 20261129-231500.mp4". 곡이 없으면 녹음처럼 "hvd-..."
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    const auto name = juce::File::createLegalFileName (title.trim()).substring (0, 80).trim();
    request.output = output != juce::File() ? output
                                            : getRecordingsFolder().getChildFile ((name.isNotEmpty() ? name + " " : juce::String ("hvd-")) + stamp + ".mp4");
    return request;
}

juce::String Session::launchVideo (const VideoExport::Request& request)
{
    videoMessage.clear();
    videoExport.onFinished = [this]
    {
        const auto failure = videoExport.getError();
        videoMessage = failure.isNotEmpty() ? failure : ko ("저장: ") + videoExport.getOutput().getFileName();

        // 악보 영상의 임시 로그는 다 쓴 뒤에 지운다.
        if (scoreVideoLog != juce::File())
            std::exchange (scoreVideoLog, juce::File()).deleteFile();

        sendChangeMessage();
    };

    if (! videoExport.start (request))
        return ko ("영상 만들기를 시작하지 못했습니다");

    sendChangeMessage();
    return {};
}

juce::String Session::startVideo (const juce::File& logFile, double startSeconds, double endSeconds, const juce::String& title,
                                  const juce::File& output)
{
    if (videoExport.isRunning())
        return ko ("이미 영상을 만들고 있습니다");

    // 방금 친 것까지 파일에 넘겨 둔다 (로그는 1초에 한 번쯤만 쓴다).
    sessionLog.flush();

    auto request = makeVideoRequest (title, output);
    request.logFile = logFile;
    request.startSeconds = startSeconds;
    request.endSeconds = endSeconds;
    return launchVideo (request);
}

juce::String Session::beginVideoMark()
{
    if (! sessionLog.isActive())
        return ko ("연주 로그가 꺼져 있어 녹화할 수 없습니다");

    if (videoExport.isRunning())
        return ko ("이미 영상을 만들고 있습니다");

    videoMarkStart = sessionLog.nowSeconds();
    videoMessage.clear();
    sendChangeMessage();
    return {};
}

juce::String Session::endVideoMark()
{
    const auto start = std::exchange (videoMarkStart, -1.0);
    const auto end = sessionLog.nowSeconds();
    sendChangeMessage();

    if (start < 0.0)
        return {};

    const auto log = sessionLog.getFile();

    if (log == juce::File())
        return ko ("친 것이 없습니다");

    return startVideo (log, start, end, backings.getOriginalFile (trackFile).getFileNameWithoutExtension());
}

void Session::cancelVideo()
{
    videoExport.cancel();
    videoMessage.clear();
    sendChangeMessage();
}

void Session::unloadTrack()
{
    track.setPlaying (false);
    track.setTrack (nullptr);
    trackFile = juce::File();
    trackWaveform.reset();
    drumlessProblem.clear();
    sendChangeMessage();
}

void Session::setTrackGain (float gain)
{
    track.setGain (juce::jlimit (0.0f, 1.5f, gain));
    markSettingEdited ("trackGain", track.getGain());
}

//==============================================================================
juce::String Session::startRecording (bool includeTrack)
{
    const auto name = "hvd-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav";
    const auto error = audio.startRecording (getRecordingsFolder().getChildFile (name), includeTrack);

    // 지난 녹음의 알림은 새 녹음을 시작하면 지운다.
    if (! recordingMessages.isEmpty())
    {
        recordingMessages.clear();
        updateMessages();
    }

    sendChangeMessage();
    return error;
}

void Session::stopRecording()
{
    const auto wasRecording = audio.isRecording();
    audio.stopRecording();

    if (const auto dropped = audio.getDroppedSeconds(); wasRecording && dropped > 0.0)
    {
        recordingMessages.add (ko ("녹음: 디스크가 밀려 ") + juce::String (dropped, 1) + ko ("초가 빠졌습니다 (") + audio.getRecordingFile().getFileName() + ")");
        updateMessages();
    }

    sendChangeMessage();
}

//==============================================================================
void Session::startTake()
{
    takes.start (audio.getTrackSync());
    sendChangeMessage();
}

void Session::stopTake()
{
    if (! takes.isRecording())
        return;

    drainHitEvents();    // 그때까지 친 것을 마저 담는다
    takes.stop();
    sendChangeMessage();
}

void Session::playTake()
{
    stopTake();

    if (shownKit != nullptr && takes.play (*shownKit))
        sendChangeMessage();
}

void Session::stopTakePlayback()
{
    if (takes.stopPlayback())
        sendChangeMessage();
}

juce::String Session::exportTakeAsMidi (const juce::File& file) const
{
    if (shownKit == nullptr)
        return ko ("기록한 연주가 없습니다");

    return takes.exportMidi (file, *shownKit, engine.getTempo());
}

juce::String Session::importTakeFromMidi (const juce::File& file, bool* importedOut)
{
    if (importedOut != nullptr)
        *importedOut = false;

    if (shownKit == nullptr)
        return ko ("킷이 없습니다");

    const auto padOfNote = [this] (int note) { return midiPads[static_cast<std::size_t> (note & 127)].load (std::memory_order_relaxed); };
    auto imported = false;
    const auto message = takes.importMidi (file, padOfNote, *shownKit, imported);

    if (imported)
        sendChangeMessage();

    if (importedOut != nullptr)
        *importedOut = imported;

    return message;
}
