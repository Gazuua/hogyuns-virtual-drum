#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "NumberField.h"
#include "Session.h"
#include "Ui.h"

/** 반주를 다루는 공통 동작. 반주 화면과 연주 · 악보 화면의 반주 줄이 함께 쓴다.
    반복 구간은 재생기(hvd::TrackPlayer)가 가진 값 하나만 본다. */
namespace transport
{

/** 곡이 열려 있는지. */
bool hasTrack (Session&);

/** 재생과 정지를 바꾼다. */
void togglePlay (Session&);

/** 처음으로. 반복 구간이 켜져 있으면 그 시작으로. */
void rewind (Session&);

/** 재생 버튼 글자: "재생" / "멈춤". */
juce::String playText (Session&);

/** 파일을 반주로 연다. 못 열면 알리고 false. 고른 폴더는 다음에 열 때의 시작 폴더가 된다. 연 곡은 최근 곡에 남는다. */
bool load (Session&, const juce::File&);

/** 음악 파일을 고르는 창을 띄우고, 고르면 연다. 열었으면 onLoaded를 부른다. */
void chooseAndLoad (Session&, std::unique_ptr<juce::FileChooser>& holder, std::function<void()> onLoaded = {});

/** 최근에 연 곡 (원곡 파일, 새것부터, 지금 있는 파일만). 설정의 "recentTracks"에 경로로 둔다. */
inline constexpr int maxRecentTracks = 8;
juce::Array<juce::File> recentTracks (Session&);

/** 곡을 최근 곡의 맨 앞에 둔다 (같은 곡은 하나만, maxRecentTracks까지). 드럼 뺀 반주는 원곡으로 적는다. */
void rememberTrack (Session&, const juce::File& file);

/** 최근 곡 메뉴를 target 아래에 띄운다. 고르면 그 곡을 열고 onLoaded를 부른다. */
void showRecentMenu (Session&, juce::Component& target, std::function<void()> onLoaded = {});

} // namespace transport

//==============================================================================
/** 반주의 재생 위치와 반복 구간을 보여 주는 막대. 누르거나 끌면 그 위치로 옮긴다.
    바탕에 곡의 파형을 그린다: 지나온 쪽은 밝은 무채색, 남은 쪽은 어두운 무채색. 구간과 마디선은 그 위에, 재생선은 불빛이다.

    연주 · 악보 화면의 반주 줄은 setSeekByHandleWhilePlaying (true)로 둔다: 재생 중에는 재생선 위의 손잡이를 끌 때만 옮기고
    (누르거나 두 번 눌러도 옮기지 않는다. 마우스로 드럼을 치다 빗나간 클릭이 곡을 옮기지 않게), 멈춘 동안에는 한 번 눌러 옮긴다.
    반주 화면의 큰 막대는 끈 채로 둔다 (언제든 눌러 옮긴다). */
class TrackBar final : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    TrackBar();

    void setState (double positionSeconds, double lengthSeconds, double loopStartSeconds, double loopEndSeconds, bool loopOn);

    /** 재생기의 지금 상태로 맞춘다. */
    void update (const hvd::TrackPlayer&);

    /** 재생기의 상태와 함께 곡의 파형을 보이고, 지금 곡이 고른 악보의 곡이면 그 악보의 마디선도 보인다
        (박자가 곡에 맞게 놓였는지 눈으로 본다). */
    void update (Session&);

    /** 바탕에 그릴 파형. nullptr이면 그리지 않는다. */
    void setWaveform (const std::shared_ptr<const hvd::TrackWaveform>& newWaveform);
    bool hasWaveform() const noexcept    { return waveform != nullptr && waveform->size() > 0; }

    /** 재생 중에는 손잡이를 끌 때만 옮긴다 (위 설명). 켜면 재생선 위에 손잡이를 그린다. */
    void setSeekByHandleWhilePlaying (bool shouldUseHandle);
    bool isSeekByHandleWhilePlaying() const noexcept    { return handleOnly; }

    /** 재생 중인지 (update가 재생기에서 읽는다. 검사에서 직접 정할 수도 있다). */
    void setPlaying (bool isPlaying);

    /** 그 자리(이 부품 안의 x)가 재생선 손잡이 위인지. */
    bool isOnHandle (float x) const;

    /** 재생 위치가 from에서 to로 옮겨 갈 때 그림이 달라지는 곳. 자리만 바뀌면 setState가 이곳만 다시 그린다. */
    juce::Rectangle<int> areaBetween (double fromSeconds, double toSeconds) const;

    std::function<void (double seconds)> onSeek;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void seekTo (const juce::MouseEvent& event);
    float xOf (double seconds) const;
    void drawWaveform (juce::Graphics&, float playheadX) const;
    void updateTooltip();

    double position = 0.0, length = 0.0, loopStart = 0.0, loopEnd = 0.0;
    bool loopEnabled = false;

    bool handleOnly = false, playing = false;
    bool pressSeeks = false, dragging = false;    // 이번 누르기로 옮기는지, 끌기 시작했는지

    std::vector<double> barSeconds;     // 마디가 시작하는 곡 안의 시각. 비어 있으면 마디선을 그리지 않는다
    std::uint32_t barsSerial = 0;       // 그 마디선을 만든 악보의 번호
    bool barsShown = false;

    std::shared_ptr<const hvd::TrackWaveform> waveform;
};

//==============================================================================
/** 연주 · 악보 화면 아래의 반주 줄 (높이 size::transport 56):
    [재생/멈춤] [처음으로] 곡 이름 [파형 진행 막대] 0:42 / 3:36  구간 · 속도 | 박자 기록.

    재생 중에는 파형 · 구간 · 속도가 누르기를 받지 않는다: 구간과 속도는 값만 보이고, 막대는 재생선 손잡이 끌기만 받는다
    (드럼 바로 아래라 빗나간 클릭이 곡을 옮기거나 구간을 끄지 않게). 멈춘 동안에는 막대를 한 번 눌러 옮기고,
    [구간 0:15–0:27] 스위치로 구간 반복을 켜고 끄고, [속도 100%] 칸을 끌어 속도를 바꾼다 (두 번 눌러 적기는 없다).
    곡이 없으면 [반주 열기 | 최근 곡 ▾]와 '끌어 놓아도 열림'. 음악 파일을 끌어 놓아도 열린다.
    오른쪽 끝에는 메트로놈을 켜고 친 박자 기록을 적는다. */
class TrackStrip final : public juce::Component,
                         public juce::FileDragAndDropTarget
{
public:
    explicit TrackStrip (Session& sessionToUse);

    /** 화면의 tick에서 부른다. */
    void update();

    void resized() override;
    void paint (juce::Graphics&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    // 검사용
    TrackBar& getBar() noexcept                      { return bar; }
    juce::Button& getLoopSwitch() noexcept            { return loopChip; }
    ui::NumberField& getSpeedField() noexcept         { return speedField; }
    bool isShowingValuesOnly() const noexcept         { return shownPlaying; }

private:
    /** 밝은 둥근 재생 · 멈춤 버튼 (36). 곡이 없으면 꺼진 모양. */
    class PlayButton final : public juce::Button
    {
    public:
        PlayButton();
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool showsPause = false;
    };

    void layoutTrack();
    void updateValues();
    juce::String loopText() const;
    juce::String speedText() const;

    Session& session;
    bool hasTrack = false;
    bool dragOver = false;
    bool shownPlaying = false;    // 재생 중 모양 (구간 · 속도는 값만)
    int tickCount = 0;
    int shownSecond = -1;
    juce::File shownFile;

    // 마지막으로 적은 구간 · 속도 (틱마다 견준다)
    struct ShownValues
    {
        double loopStart = -1.0, loopEnd = -1.0;
        bool loopOn = false;
        float speed = -1.0f;
        bool trainer = false;

        bool operator== (const ShownValues&) const = default;
    };

    ShownValues shownValues;

    PlayButton playButton;
    ui::IconButton rewindButton { ui::Icon::toStart, ko ("처음으로") };
    ui::SplitButton openButton;
    juce::Label nameLabel, timeLabel;
    TrackBar bar;
    ui::SwitchChip loopChip;
    ui::NumberField speedField { 50, 150, "%", 3.0f };

    // paint가 그리는 것들
    juce::String timingText, valuesLoop, valuesSpeed;
    juce::Rectangle<int> band, dropHint, valuesArea, speedBox, timingArea;
    int dividerX = 0;

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackStrip)
};
