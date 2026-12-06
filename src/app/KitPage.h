#pragma once

#include <memory>
#include <optional>

#include "DocumentBar.h"
#include "KitView.h"
#include "Session.h"
#include "Ui.h"

/** 킷 편집 화면. 킷을 고르고 복제하고, 패드마다 소리와 샘플을 바꾸고 음량, 피치 등을 조절한다.
    왼쪽은 패드 목록(악기마다 묶음), 오른쪽은 고른 패드: 머리줄(이름, 치는 키, 들어 보기), 소리 카드(넘기기와 무대 미리보기),
    조절 카드, 믹서 값 줄(읽기만), 샘플 카드(세기 단계), 끌어 놓는 자리와 [삭제]. 창 높이가 모자라면 카드를 줄인다. */
class KitPage final : public ui::Page,
                      public juce::FileDragAndDropTarget,
                      private juce::ChangeListener,
                      private juce::ListBoxModel
{
public:
    explicit KitPage (Session& sessionToUse);
    ~KitPage() override;

    void pageShown() override;     // 믹서에서 바꾼 음량 등을 다시 읽는다
    void pageHidden() override;
    void shortcutPressed (const juce::KeyPress&) override;    // Ctrl+Z, Ctrl+Y: 되돌리기, 다시

    void resized() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /** 소리를 넘겨 본 뒤 처음 소리로 돌아갈 수 있는지 (자체 검사). */
    bool canGoBackToFirstSound() const    { return firstSoundButton.isVisible(); }
    void goBackToFirstSound();

    /** [›]를 누른 것과 같다: 고른 패드의 다음 소리 (화면 찍기, 자체 검사). */
    void browseNextSound()                { nextSoundButton.onClick(); }

    /** 샘플 카드의 [펼치기] · [접기]와 같다 (화면 찍기, 자체 검사). */
    void showSampleFiles (bool shouldShow);

private:
    /** 킷이 바뀌었을 때만 다시 채운다. 반주나 영상 알림에 다시 채우면 고치던 값이 파일 값으로 돌아간다.
        킷 폴더만 늘었으면(복제가 끝남) 목록만 다시 읽는다. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (session.getDocumentsSerial() != shownDocuments)
        {
            rebuild();
        }
        else if (session.getKitListSerial() != shownKitList)
        {
            shownKitList = session.getKitListSerial();
            documents.refresh();
        }
    }

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;

    DocumentBar::Source makeDocumentSource();

    void rebuild();
    void showPad();
    void updateShortcuts();
    void layoutEditor();
    void fitPadRows();
    juce::String selectedPadId() const;

    void chooseSamples (bool append);
    void applySamples (const juce::Array<juce::File>& files, bool append);
    void chooseSound (int index);
    void showSoundMenu();
    void renamePad();
    void addPad();
    void removePad();
    void importKit();
    void importSfzKit();
    void exportKit();
    void revealSamples();

    /** 무대 미리보기: 드럼 그림을 그림 한 장으로 그려 두고, 고른 패드 둘레만 잘라 보인다. */
    void renderStage();
    void paintPreview (juce::Graphics&, juce::Rectangle<int> area) const;

    void paintHeader (juce::Graphics&) const;
    void paintMixerRow (juce::Graphics&) const;
    void paintLayers (juce::Graphics&) const;

    struct Field
    {
        juce::Label caption;
        juce::Slider slider;
        juce::Identifier name;
    };

    /** 모아 둔 소리를 고르는 큰 버튼: 소리 이름(굵게)과 한 줄 설명, 오른쪽에 ▾. 누르면 목록 메뉴. */
    class SoundPicker final : public juce::Button
    {
    public:
        SoundPicker() : juce::Button ("sound") {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

        /** 설명을 둘째 줄에 적을 만큼 높은지 (낮으면 이름만 한 줄). */
        bool showsDetail() const    { return detail.isNotEmpty() && getHeight() >= 44; }

        juce::String title, detail;
    };

    /** 끌어 놓는 자리: 점선 칸과 안내 한 줄. 눌러도 파일을 고른다 (Ctrl을 누르고 누르면 더하기). */
    class DropArea final : public juce::Component,
                           public juce::SettableTooltipClient
    {
    public:
        DropArea();
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;

        std::function<void (bool append)> onClick;
    };

    /** 소리를 넘겨 보기 시작할 때의 모습. [처음 소리로]가 이것으로 되돌린다 (같은 악기로 함께 바뀐 패드까지).
        패드의 소리 항목만 되돌리고 음량 등 다른 값은 그대로 둔다. */
    struct SoundBrowse
    {
        juce::String kitFolder, pad, firstName;
        struct Saved
        {
            juce::String pad;
            juce::var sound, layers, samples;
        };
        std::vector<Saved> saved;
    };

    Session& session;
    std::uint32_t shownDocuments = 0;    // 마지막으로 다시 채운 때의 Session::getDocumentsSerial()
    std::uint32_t shownKitList = 0;      // 마지막으로 목록을 읽은 때의 Session::getKitListSerial()
    DocumentBar documents;
    int selectedPad = 0;
    bool updating = false;
    bool filesShown = false;        // 샘플 파일 목록을 펼쳤는지
    bool hasSamples = false;        // 고른 패드에 샘플이 있는지
    bool fileDragOver = false;      // 소리 파일을 끌고 들어와 있는지
    bool dropAppends = false;       // 끄는 동안 Ctrl을 누르고 있는지 (놓으면 더하기)
    bool compact = false;           // 높이가 모자라 카드를 줄였는지
    bool showLayers = false;        // 샘플 카드에 세기 단계 막대를 그리는지
    bool mixerShown = true;         // 믹서 값 줄을 보이는지 (파일 목록을 펼쳤는데 높이가 모자라면 숨긴다)
    bool stageStale = true;         // 숨어 있는 동안 킷·키 배열이 바뀌어 무대 그림을 다시 그려야 하는지
    std::optional<SoundBrowse> browse;

    // 자리 (paint와 마우스가 함께 쓴다)
    juce::Rectangle<int> listPanel, listHeader, editorPanel, editorArea;
    juce::Rectangle<int> headerArea, keysArea, soundCard, previewArea, noteArea, controlsCard, mixerCard, samplesCard, layersArea;

    juce::Label kitInfo, padTitle, previewCaption, silencedNote;
    juce::ListBox padList { {}, this };
    juce::TextButton addPadButton, removePadButton;
    juce::TextButton renamePadButton, softButton, mediumButton, hardButton;
    std::array<Field, 4> fields;    // 음량, 피치, 시작, 세기 곡선 (팬·리버브는 믹서)

    // 머리줄: 고른 패드를 치는 키
    juce::StringArray padKeys;

    // 모아 둔 소리 고르기
    juce::Label soundCaption, soundCount;
    SoundPicker soundPicker;
    juce::TextButton previousSoundButton, nextSoundButton, firstSoundButton;
    juce::ToggleButton familyButton;

    // 믹서 값 (읽기만)
    juce::TextButton mixerButton;

    // 샘플 파일
    juce::Label samplesCaption, samplesSummary, samplesText;
    juce::Viewport samplesList;      // 펼친 파일 목록 (samplesText). 칸보다 길면 넘긴다
    juce::TextButton filesButton, expandButton, replaceButton, appendButton;
    DropArea dropArea;
    std::vector<int> layerCounts;    // 세기 단계마다 샘플 수 (여린 것부터)

    // 무대 미리보기
    KitView previewView;
    juce::Image previewStage;
    std::vector<int> shownAs;        // 패드 → 그림에서 그 패드를 보이는 패드

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KitPage)
};
