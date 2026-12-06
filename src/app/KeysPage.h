#pragma once

#include <functional>
#include <vector>

#include "DocumentBar.h"
#include "KeyboardView.h"
#include "Session.h"
#include "Ui.h"

//==============================================================================
/** 페달이 바꿀 패드 한 쌍: [원래 패드] → [바꿔 칠 패드] */
class PadSwapPicker final : public juce::Component
{
public:
    juce::ComboBox from, to;
    juce::Label arrow;

    void resized() override
    {
        auto area = getLocalBounds();
        const auto half = (area.getWidth() - 24) / 2;
        from.setBounds (area.removeFromLeft (half));
        to.setBounds (area.removeFromRight (half));
        arrow.setBounds (area);
    }
};

//==============================================================================
/** 페달을 등록하는 동안 키보드 그림의 기능 키 줄에 겹쳐 띄우는 띠. 페달 스위치 자리는 가리지 않는다. */
class PedalBanner final : public juce::Component
{
public:
    juce::Label text, keys;
    juce::TextButton doneButton, cancelButton;

    void paint (juce::Graphics&) override;
    void resized() override;
};

//==============================================================================
/** 메뉴를 여는 버튼을 콤보 상자처럼 그린다: 글자는 왼쪽, 오른쪽에 ▾ ("함께 칠 패드"). 옆 콤보들과 모양을 맞춘다. */
class MenuBoxButton final : public juce::Button
{
public:
    MenuBoxButton() : juce::Button ("menuBox") {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

//==============================================================================
/** 키 배열 편집 화면. 키를 고르고 그 키가 할 일을 정한다. 고치면 바로 파일에 저장되고 연주에 반영된다. */
class KeysPage final : public ui::Page,
                       private juce::ChangeListener
{
public:
    explicit KeysPage (Session& sessionToUse);
    ~KeysPage() override;

    void tick() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;
    void pageShown() override;
    void pageHidden() override;
    void shortcutPressed (const juce::KeyPress&) override;    // Ctrl+Z, Ctrl+Y: 되돌리기, 다시

    /** [누른 키 따라가기]를 켠 동안은 누른 키를 살펴보는 중이라 앱 단축키(F3, Home, Esc)를 쓰지 않는다. */
    bool isWatchingKeys() const override    { return followButton.getToggleState(); }
    juce::Button& getFollowButton() noexcept    { return followButton; }    // 검사용

private:
    /** 킷이나 키 배열이 바뀌었을 때만 다시 채운다. 반주·녹음·영상 알림은 이 화면과 상관없다.
        다시 채워도 커서가 있는 패턴 칸의 글은 showBinding이 덮지 않는다. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (session.getDocumentsSerial() != shownDocuments)
            rebuild();
    }

    DocumentBar::Source makeDocumentSource();

    void pedalButtonClicked();
    void startPedalLearning();
    void updatePedalStatus();

    void rebuild();
    void updateShortcuts();
    void updateHeldText();
    void selectKey (hvd::KeyCode key);
    void showBinding();
    void layoutEditor();
    void commit();

    /** 패턴 칸에 적은 것을 그 칸을 채운 줄에 넣는다 (바뀌었을 때만). */
    void commitSteps();

    /** 반복·버즈 롤의 간격과 패턴의 박 나눔을 콤보에 보인다. 목록에 없는 값은 그 값을 항목으로 넣어 보인다. */
    void showRate (const juce::var& binding, bool buzz);
    void showDivision (double division);

    int currentBindingIndex() const;
    juce::String padName (const juce::String& padId) const;

    /** 키 배열 줄 하나를 키 캡에 적을 짧은 글로: 패드나 동작 ("스네어", "멈춤")과 타격 방식 꼬리 ("플램"). */
    struct Description
    {
        juce::String text, tag;
        juce::String full() const    { return tag.isEmpty() ? text : text + " " + tag; }
    };

    Description describe (int index) const;

    void addBinding();
    void removeBinding();
    void startQuickAssign();

    /** 빠른 지정: key가 pad를 치게 한다. 동작이 없으면 더하고, 패드 하나를 치는 줄 하나뿐이면 그 패드를 바꾸고, 아니면 물어본다. */
    void assignKey (hvd::KeyCode key, const juce::String& pad);
    void showPadsMenu();
    void actionChanged();
    void strokeChanged();
    void fillPadCombo (juce::ComboBox& combo, bool withNone) const;
    juce::String comboPadId (const juce::ComboBox& combo) const;

    /** 편집 칸의 항목. 이 순서대로 세 칸짜리 격자에 놓인다. */
    enum class RowId
    {
        action, pad, pads, velocity, stroke,
        rate, accent, soft, gap, steps, division,
        pressPad, releasePad, heldSwap, releasedSwap, splashPad,
        count
    };

    struct Row
    {
        juce::Label caption;
        juce::Component* control = nullptr;
        bool shown = false;
    };

    Row& row (RowId id)    { return rows[static_cast<std::size_t> (id)]; }

    Session& session;
    std::uint32_t shownDocuments = 0;    // 마지막으로 다시 채운 때의 Session::getDocumentsSerial()
    DocumentBar documents;
    KeyboardView keyboard;
    std::vector<std::vector<int>> bindingsByKey;    // 키 코드 → 키 배열 문서의 줄 번호들
    juce::StringArray padIds;
    hvd::KeyCode selectedKey = hvd::invalidKey;
    int selectedSlot = 0;
    bool updating = false;
    int stepsLine = -1;                 // 패턴 칸을 채운 키 배열 줄. 패턴이 안 보이면 -1
    juce::String stepsKeyName;          // 그 줄의 키 이름 (그 사이 줄 번호가 바뀌었는지 알아보려고)
    std::uint32_t seenKeyPressCount = 0;
    int tickCount = 0;

    bool pedalConnected = false;
    bool heldShort = false;             // 동시 입력 칩을 줄여 "3 · 최대 3"으로 적는지 (윗줄이 좁을 때)
    juce::String shownChip;             // 칩에 놓아 둔 글

    juce::Label quickCaption, heldLabel, pedalLabel, keyTitle, emptyHint;
    juce::Rectangle<int> editorPanel, pedalChip, heldChip;      // paint가 바탕을 그리는 자리
    juce::Rectangle<int> titleArea, fieldsArea;                 // 편집 칸의 제목 줄과 항목 자리
    juce::ComboBox quickPadCombo;
    juce::TextButton quickButton, pedalButton, addButton, removeButton, emptyAddButton;
    ui::IconButton resetHeldButton { ui::Icon::refresh, {} };    // 동시 입력의 최대 지우기
    PedalBanner banner;
    juce::OwnedArray<juce::TextButton> slotButtons;    // 한 키에 동작이 여럿일 때의 탭
    juce::ToggleButton followButton;

    juce::ComboBox actionCombo, padCombo, strokeCombo, rateCombo, divisionCombo, pressPadCombo, releasePadCombo, splashPadCombo;
    PadSwapPicker heldSwap, releasedSwap;
    MenuBoxButton padsButton;
    juce::Slider velocitySlider, accentSlider, softSlider, gapSlider;
    juce::TextEditor stepsEditor;
    std::array<Row, static_cast<std::size_t> (RowId::count)> rows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeysPage)
};
