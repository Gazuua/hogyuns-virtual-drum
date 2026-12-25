#pragma once

#include <memory>

#include "NumberField.h"
#include "Session.h"
#include "TrackControls.h"
#include "Ui.h"

/** 타격이 메트로놈의 16분음표 자리에서 얼마나 벗어났는지 점으로 보여 준다.
    가운데 띠가 "박에 맞음"(ui::timing::onBeatMs) 범위다. 아직 친 것이 없으면 그래프 대신 가운데에 안내 한 줄. */
class TimingView final : public juce::Component
{
public:
    void setTiming (const hvd::MetronomeTiming& newTiming);

    /** 아직 친 것이 없을 때 가운데에 보일 글. */
    void setEmptyText (const juce::String& text);
    bool isEmpty() const noexcept    { return timing.count == 0; }

    void paint (juce::Graphics&) override;

private:
    hvd::MetronomeTiming timing;
    int shownCount = -1;
    juce::String emptyText;
};

/** 반주, 녹음 · 녹화, MIDI 기록(친 것을 기록해 다시 듣기 · 내보내기), 박자 연습 화면. */
class TrackPage final : public ui::Page,
                        public juce::FileDragAndDropTarget,
                        private juce::ChangeListener
{
public:
    explicit TrackPage (Session& sessionToUse);
    ~TrackPage() override;

    void tick() override;
    bool canStopJob (statusjobs::Job) const override;
    void toggleVideo();

    /** MIDI 기록 칸을 펼쳤는지 (설정 "trackMidi", 기본 접힘). 기록하거나 다시 듣는 동안에는 늘 펼친다. */
    bool isMidiShown() const;
    void setMidiShown (bool shouldShow);

    /** 박자 연습 칸의 [메트로놈 켜기] (자체 검사). */
    juce::Button& getMetronomeButton() noexcept    { return metronomeButton; }

    /** 영상 방향: 녹화 버튼의 ▾ 메뉴와 같은 일 (설정 "videoPortrait", 연습 기록 화면과 함께 쓴다). */
    void setVideoPortrait (bool portrait);
    bool showsVideoPortrait() const;
    juce::String getVideoMenuText() const    { return videoButton.getMenuValue(); }    // ▾ 칸의 글 "가로", "세로 3D" (자체 검사)
    void resized() override;
    void paint (juce::Graphics&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override    { refresh(); }

    void refresh();
    void setLoop (double start, double end, bool enabled);
    void trainerSettingChanged (ui::NumberField& changed);
    void updateLoop();
    void updateTrackName();
    void updateEmptyParts();    // 접은 MIDI 칸, 빈 박자 연습 칸의 [메트로놈 켜기]
    void toggleRecording();
    void exportMidi();
    void importMidi();

    Session& session;
    int tickCount = 0;
    bool hasTrack = false;
    bool dragOver = false;    // 소리 파일을 끌고 들어와 있는 동안
    std::array<juce::Rectangle<int>, 4> sections;
    juce::Rectangle<int> dropZone;

    // 반주
    juce::Label trackTitle, trackName, timeLabel, gainCaption, speedCaption, loopLabel, trainLabel, dropLabel;
    juce::TextButton openButton, playButton, rewindButton, loopStartButton, loopEndButton;
    ui::IconButton unloadButton { ui::Icon::close, {} };    // 곡 빼기
    juce::ToggleButton loopToggle, trainToggle, drumlessToggle;    // 구간 반복, 속도 올리기, 드럼 빼기
    juce::Slider gainSlider, speedSlider;
    TrackBar bar;

    // 속도 올리기 설정: 시작, 목표, 단계(한 번에 올리는 폭), 통과(박에 맞음 기준) (퍼센트)
    std::array<juce::Label, 4> trainCaptions;
    ui::NumberField trainStart { 50, 150, "%", 3.0f, true }, trainTarget { 50, 150, "%", 3.0f, true },
                    trainStep { 1, 25, "%", 8.0f, true }, trainPass { 50, 100, "%", 4.0f, true };

    // 녹음 · 녹화
    juce::Label recordTitle, recordLabel;
    juce::TextButton recordButton, recordFolderButton;
    ui::SplitButton videoButton;    // [● 녹화 | 가로 ▾]
    juce::ToggleButton recordTrackToggle;
    void showVideoChoice();

    bool shownPortrait = false;

    // MIDI 기록
    juce::Label takeTitle, takeLabel;
    juce::TextButton takeRecordButton, takePlayButton, takeExportButton, takeImportButton;
    ui::IconButton midiFoldButton { ui::Icon::chevronDown, {} };    // 접기 · 펼치기
    bool midiShownLaidOut = false;

    // 박자 연습
    juce::Label timingTitle, timingLabel;
    juce::TextButton timingResetButton, metronomeButton;    // 다시 재기, 메트로놈 켜기 (아직 친 것이 없고 꺼져 있을 때)
    TimingView timingView;

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TrackPage)
};
