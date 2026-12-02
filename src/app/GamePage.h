#pragma once

#include <array>
#include <memory>
#include <vector>

#include "GameHighway.h"
#include "GameRunner.h"
#include "MouseRouter.h"
#include "Session.h"
#include "Ui.h"

/** 리듬 게임 화면. 음악 폴더의 곡을 고르고, 채보를 만들고, 한 판을 한다. */
class GamePage final : public ui::Page,
                       private juce::ChangeListener,
                       private juce::TableListBoxModel
{
public:
    explicit GamePage (Session& sessionToUse);
    ~GamePage() override;

    void tick() override;
    void pageShown() override;
    void pageHidden() override;
    bool escapePressed() override;
    bool hidesTransport() const override    { return playView; }
    void resized() override;
    void paint (juce::Graphics&) override;

    GameRunner& getRunner() noexcept    { return runner; }
    GameHighway& getHighway() noexcept  { return highway; }

    /** 곡 없이 연습 패턴으로 한 판을 시작한다 (화면 캡처와 자체 검사용). 실패하면 이유를 돌려준다. */
    juce::String startDemo (bool autoplay);

    /** 목록의 곡으로 한 판을 시작한다. 실패하면 이유를 돌려준다. */
    juce::String startSong (int songIndex, bool autoplay);

    /** 곡을 고른다. 곡 목록을 다시 훑어 번호가 바뀌어도 같은 곡이 골라져 있다. */
    void selectSong (const juce::File& songFile);

    /** 목록에서 골라진 줄의 곡. 없으면 빈 값. */
    juce::File getSelectedSong() const;

    /** 한 판을 그만두고 곡 고르기로 돌아간다. */
    void endPlay();

private:
    // 곡 목록 표
    int getNumRows() override                         { return static_cast<int> (rows.size()); }
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void cellDoubleClicked (int row, int column, const juce::MouseEvent&) override;
    void sortOrderChanged (int newSortColumnId, bool isForwards) override;

    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    void rebuildRows();
    void updateSelection();
    void updateLanes();
    void updateProgress();
    void setPlayView (bool shouldShowPlay);
    void setSettingsOpen (bool shouldOpen);
    void showChartMenu();
    void analyseMissing();
    void analyseSimple();
    void rescan();
    void updatePlayButtons();
    void finished();
    void startSelected();
    void chooseFolder();
    int getLevel() const;
    void setLevel (int level);

    /** 곡 파일의 지금 목록 번호. 목록에 없으면 -1. */
    int songIndexOf (const juce::File& songFile) const;

    /** 표의 줄이 가리키는 곡 번호. 곡 목록을 다시 훑은 뒤 표를 아직 다시 만들지 않았으면 -1일 수 있다. */
    int songOfRow (int row) const;

    // 마우스로 레인 치기. 연주 화면의 드럼 그림처럼 입력 스레드가 받아 바로 친다.
    void publishLaneTargets();
    void playLaneClick (const MouseRouter::Click& click);
    const std::vector<std::uint16_t>& chokesOf (int pad) const;

    Session& session;
    ChartLibrary& library;
    GameRunner runner;
    std::uint32_t shownDocuments = 0;    // 레인을 마지막으로 만든 때의 Session::getDocumentsSerial()
    GameHighway highway;

    // 곡 고르기
    juce::Label folderLabel, songTitleLabel, songInfoLabel, levelLabel, speedLabel, scrollLabel, offsetLabel, orderLabel, progressLabel;
    juce::TextButton folderButton, startButton;
    ui::IconButton rescanButton { ui::IconButton::Icon::refresh, ko ("새로 고침") };
    ui::ChevronButton chartButton { ui::ChevronButton::Style::menu };          // 채보 만들기 메뉴
    ui::ChevronButton settingsButton { ui::ChevronButton::Style::disclosure };  // 한 판 설정 펼치기
    std::array<juce::TextButton, hvd::numChartLevels> levelButtons;
    juce::TextEditor searchEditor;
    juce::ToggleButton chartedToggle, drumlessToggle, relaxedToggle, autoplayToggle;
    juce::Slider speedSlider, scrollSlider, offsetSlider;
    juce::ComboBox orderCombo;
    juce::TableListBox songTable;
    std::unique_ptr<juce::FileChooser> chooser;
    bool useSeparator = false;          // 드럼을 분리해서 받아 적기
    bool settingsOpen = false;
    int missingCharts = 0;              // 목록에서 채보 없는 곡 수
    int simpleCharts = 0;               // 목록에서 간이 채보(드럼을 분리하지 않고 만든 것)인 곡 수
    bool rowsStale = false;             // 숨어 있는 동안 곡 목록이 바뀌었다
    bool startWaiting = false;          // 고른 곡의 채보를 만드는 중이라 [시작]을 꺼 두었다
    juce::Rectangle<int> progressArea;  // 분석 중일 때 목록 위의 진행 줄
    float progressFraction = 0.0f;

    // 연주 중
    juce::TextButton pauseButton, stopButton, retryButton, backButton, applyOffsetButton;
    juce::ToggleButton playAutoToggle;

    // 곡은 목록 번호가 아니라 파일로 기억한다. 새로 고침이나 폴더 바꾸기로 목록이 다시 만들어지면 번호가 바뀐다.
    std::vector<int> rows;              // 표의 줄 → 곡 번호
    juce::File selectedFile;            // 고른 곡
    juce::File playingFile;             // 지금 하는 곡. 연습 패턴이면 빈 값
    int playingLevel = 0;
    juce::File pendingStartFile;        // 분석이 끝나면 바로 시작할 곡
    int sortColumn = 0;
    bool sortForwards = true;
    bool playView = false;
    bool resultRecorded = false;
    juce::Rectangle<int> sidePanel;
    int tickCount = 0;

    MouseRouter mouse { session, [this] (const MouseRouter::Click& click) { playLaneClick (click); } };
    std::vector<std::vector<std::uint16_t>> chokeSets;     // 패드마다 오른쪽 단추로 함께 멈출 패드들 (updateLanes가 채운다)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GamePage)
};
