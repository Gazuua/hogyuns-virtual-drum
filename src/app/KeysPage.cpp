#include "KeysPage.h"

#include "Json.h"
#include "Shortcuts.h"

namespace
{

constexpr int rowCaptionHeight = 20;    // 편집 항목의 이름 줄

struct Choice
{
    const char* value;
    const char* label;
    const char* tip = nullptr;    // 고른 동안 콤보의 툴팁 (괄호 설명 대신)
};

constexpr Choice actions[] = {
    { "hit", "패드 치기" },
    { "choke", "울리는 소리 멈추기" },
    { "accent", "악센트", "누르는 동안 세게" },
    { "ghost", "고스트", "누르는 동안 약하게" },
    { "pedal", "페달", "누르는 동안이나 뗀 동안 패드 바꾸기" },
    { "tapTempo", "탭 템포" },
    { "metronome", "메트로놈 켜고 끄기" },
};

constexpr Choice strokes[] = {
    { "single", "단타" },
    { "downUp", "누를 때와 뗄 때 한 번씩" },
    { "double", "더블", "두 번" },
    { "flam", "플램", "꾸밈음 + 본음" },
    { "drag", "드래그", "꾸밈음 둘 + 본음" },
    { "repeat", "반복", "누르는 동안 연타" },
    { "buzz", "버즈 롤", "누르는 동안 촘촘히 연타" },
    { "pattern", "패턴", "누르면 시작, 다시 누르면 멈춤" },
};

constexpr Choice rates[] = {
    { "1/4", "4분음표" },
    { "1/8", "8분음표" },
    { "1/8t", "8분 셋잇단" },
    { "1/16", "16분음표" },
    { "1/16t", "16분 셋잇단" },
    { "1/32", "32분음표" },
    { "follow", "직전에 친 간격 따라가기" },
};

constexpr int divisions[] = { 2, 3, 4, 6, 8 };

// 목록에 없는 값(파일에 손으로 적은 값)을 그대로 보이려고 잠깐 넣는 항목의 번호. 고르면 아무것도 바꾸지 않는다.
constexpr int writtenValueId = 100;

// 버즈 롤에 간격을 적지 않았을 때 코어가 쓰는 간격 (Mapping.cpp buildStroke)
constexpr double defaultBuzzIntervalMs = 85.0;

/** 고른 항목의 설명을 콤보의 툴팁으로. */
template <std::size_t N>
void showChoiceTip (juce::ComboBox& combo, const Choice (&choices)[N], int index)
{
    const auto* tip = juce::isPositiveAndBelow (index, static_cast<int> (N)) ? choices[static_cast<std::size_t> (index)].tip : nullptr;
    combo.setTooltip (tip != nullptr ? ko (tip) : juce::String());
}

template <std::size_t N>
void fillChoices (juce::ComboBox& combo, const Choice (&choices)[N])
{
    for (std::size_t i = 0; i < N; ++i)
        combo.addItem (ko (choices[i].label), static_cast<int> (i) + 1);
}

/** 목록에서 value의 자리. 없으면 -1 (첫 항목으로 잘못 보이지 않게). */
template <std::size_t N>
int indexOfChoice (const Choice (&choices)[N], const juce::String& value)
{
    for (std::size_t i = 0; i < N; ++i)
        if (value == choices[i].value)
            return static_cast<int> (i);

    return -1;
}

/** 키 하나로 패드 하나를 세기 1로 치는 새 줄. */
juce::var makeHitBinding (hvd::KeyCode key, const juce::String& pad)
{
    auto* binding = new juce::DynamicObject();
    binding->setProperty ("key", fromUtf8 (hvd::keyName (key)));
    binding->setProperty ("pad", pad);
    binding->setProperty ("velocity", 1.0);
    return juce::var (binding);
}

/** 키 배열 문서에서 그 키의 줄 번호들. */
std::vector<int> linesOfKey (const KeymapDocument& keymap, hvd::KeyCode key)
{
    const auto name = fromUtf8 (hvd::keyName (key));
    std::vector<int> lines;

    for (int i = 0; i < keymap.getNumBindings(); ++i)
        if (keymap.getBinding (i)["key"].toString() == name)
            lines.push_back (i);

    return lines;
}

/** 장치의 보고 간격을 화면에 보여 줄 글로. */
juce::String intervalText (const hvd::ReportInterval& interval)
{
    if (! interval.enough)
        return ko ("재는 중 ") + juce::String (interval.numSamples) + "/" + juce::String (hvd::ReportInterval::samplesNeeded);

    // 어느 간격에도 맞지 않으면 잴 수 있는 것보다 촘촘하거나, 컴퓨터가 바빠서 시각이 흔들린 것이다.
    if (interval.intervalMs <= 0.0)
        return ko ("1ms 이하 또는 불규칙");

    return ko ("약 ") + juce::String (juce::roundToInt (interval.intervalMs)) + "ms";
}

} // namespace

//==============================================================================
KeysPage::KeysPage (Session& sessionToUse)
    : session (sessionToUse),
      documents (makeDocumentSource())
{
    addAndMakeVisible (documents);

    ui::setupToggle (*this, followButton, ko ("누른 키 따라가기"), {}, true);

    ui::setupLabel (*this, pedalLabel, {}, ui::Text::caption);
    pedalLabel.setMinimumHorizontalScale (0.75f);
    ui::setupButton (*this, pedalButton, ko ("페달 등록"), [this] { pedalButtonClicked(); });

    keyboard.onKeyClicked = [this] (hvd::KeyCode key) { selectKey (key); };
    keyboard.isKeyHeld = [this] (hvd::KeyCode key) { return session.isKeyHeld (key); };
    addAndMakeVisible (keyboard);

    // 페달을 등록하는 동안 키보드 그림 윗줄에 겹쳐 띄우는 띠 (그림보다 나중에 넣어야 위에 보인다)
    ui::setupLabel (banner, banner.text, ko ("왼쪽 스위치부터 밟으세요"), ui::Text::section);
    ui::setupLabel (banner, banner.keys, {}, ui::Text::body);
    ui::setupButton (banner, banner.doneButton, ko ("완료"), [this] { pedalButtonClicked(); });
    ui::setupButton (banner, banner.cancelButton, ko ("취소"), [this]
    {
        session.endPedalLearning (false);
        updatePedalStatus();
    });
    ui::setButtonKind (banner.doneButton, ui::ButtonKind::primary);
    banner.cancelButton.setTooltip (shortcuts::withKey (ko ("취소"), "Esc"));
    addChildComponent (banner);

    // 동시 입력 검사: 윗줄 오른쪽의 칩 "동시 입력 3 · 최대 3 ↺". 키보드가 한꺼번에 몇 개까지 알아듣는지 본다.
    ui::setupLabel (*this, heldLabel, {}, ui::Text::caption);
    heldLabel.setTooltip (ko ("동시에 눌린 키 수와 그 최대 · 키보드가 한꺼번에 알아듣는 키 수"));
    resetHeldButton.setTooltip (ko ("최대 지우기"));
    resetHeldButton.onClick = [this] { session.resetMaxHeldKeyCount(); };
    addAndMakeVisible (resetHeldButton);

    ui::setupLabel (*this, keyTitle, {}, ui::Text::title);
    ui::setupButton (*this, addButton, ko ("동작 추가"), [this] { addBinding(); });
    ui::setButtonIcon (addButton, ui::Icon::plus);
    ui::setupButton (*this, removeButton, ko ("삭제"), [this] { removeBinding(); });
    ui::setButtonIcon (removeButton, ui::Icon::trash);
    removeButton.setTooltip (ko ("고른 동작 지우기"));

    ui::setupLabel (*this, quickCaption, ko ("빠른 지정"), ui::Text::caption);
    quickCaption.setJustificationType (juce::Justification::centredRight);
    ui::setupCombo (*this, quickPadCombo, [] {});
    quickPadCombo.setTooltip (ko ("이 패드를 칠 키 정하기"));
    ui::setupButton (*this, quickButton, ko ("키 지정"), [this] { startQuickAssign(); });
    quickButton.setTooltip (ko ("누른 뒤 칠 키를 누르기"));
    quickPadCombo.setComponentID ("quickPad");
    quickButton.setComponentID ("quickAssign");

    // 키를 고르지 않았거나 동작이 없는 키: 패널 가운데에 한 줄과 버튼
    ui::setupLabel (*this, emptyHint, {}, ui::Text::hint);
    emptyHint.setJustificationType (juce::Justification::centred);
    ui::setupButton (*this, emptyAddButton, ko ("동작 추가"), [this] { addBinding(); });
    ui::setButtonIcon (emptyAddButton, ui::Icon::plus);
    ui::setButtonKind (emptyAddButton, ui::ButtonKind::primary);

    //==============================================================================
    // 편집 항목들
    fillChoices (actionCombo, actions);
    fillChoices (strokeCombo, strokes);

    ui::setupCombo (*this, actionCombo, [this] { if (! updating) actionChanged(); });
    ui::setupCombo (*this, strokeCombo, [this] { if (! updating) strokeChanged(); });

    ui::setupCombo (*this, padCombo, [this]
    {
        const auto index = currentBindingIndex();
        const auto chosen = comboPadId (padCombo);

        if (updating || index < 0 || chosen.isEmpty())
            return;

        // 첫 패드를 고른 것으로 바꾼다. 함께 칠 패드에 있던 것이면 그 자리에서 뺀다.
        auto& keymap = session.getKeymapDocument();
        auto pads = keymap.getBindingPads (index);
        pads.removeString (chosen);
        pads.set (0, chosen);
        keymap.setBindingPads (index, pads);
        commit();
    });

    ui::setupCombo (*this, rateCombo, [this]
    {
        if (const auto index = currentBindingIndex(); ! updating && index >= 0 && rateCombo.getSelectedId() != writtenValueId)
        {
            auto& keymap = session.getKeymapDocument();
            keymap.setBindingProperty (index, "rate", rates[juce::jmax (0, rateCombo.getSelectedItemIndex())].value);
            keymap.setBindingProperty (index, "intervalMs", {});
            commit();
        }
    });

    ui::setupCombo (*this, divisionCombo, [this]
    {
        if (const auto index = currentBindingIndex(); ! updating && index >= 0 && divisionCombo.getSelectedId() != writtenValueId)
        {
            session.getKeymapDocument().setBindingProperty (index, "division", divisionCombo.getSelectedId());
            commit();
        }
    });

    // 페달 칸은 바꾼 항목만 고친다. 화면에 안 보이는 둘째 쌍과 다른 항목은 그대로 둔다.
    const auto pedalEdit = [this] (std::function<void (KeymapDocument&, int)> change)
    {
        return [this, change = std::move (change)]
        {
            if (const auto index = currentBindingIndex(); ! updating && index >= 0)
            {
                change (session.getKeymapDocument(), index);
                commit();
            }
        };
    };

    // 고르지 않은 칸("없음")은 그 항목을 지운다 (빈 값).
    const auto padOrNone = [this] (const juce::ComboBox& combo)
    {
        const auto id = comboPadId (combo);
        return id.isNotEmpty() ? juce::var (id) : juce::var();
    };

    ui::setupCombo (*this, pressPadCombo, pedalEdit ([this] (KeymapDocument& keymap, int index)
    {
        // 첫 패드만 바꾼다. 손으로 더 적은 패드는 그 뒤에 둔다.
        auto pads = keymap.getBindingPads (index);
        pads.remove (0);

        if (const auto pad = comboPadId (pressPadCombo); pad.isNotEmpty())
        {
            pads.removeString (pad);
            pads.insert (0, pad);
        }

        keymap.setBindingPads (index, pads);
    }));

    ui::setupCombo (*this, releasePadCombo, pedalEdit ([this, padOrNone] (KeymapDocument& keymap, int index)
    {
        keymap.setBindingProperty (index, "releasePad", padOrNone (releasePadCombo));
    }));

    ui::setupCombo (*this, splashPadCombo, pedalEdit ([this, padOrNone] (KeymapDocument& keymap, int index)
    {
        keymap.setBindingProperty (index, "splash", padOrNone (splashPadCombo));
    }));

    splashPadCombo.setComponentID ("splashPad");

    for (auto* picker : { &heldSwap, &releasedSwap })
    {
        const juce::Identifier name (picker == &heldSwap ? "swap" : "releasedSwap");
        const auto pairChanged = pedalEdit ([this, picker, name] (KeymapDocument& keymap, int index)
        {
            keymap.setBindingSwapPair (index, name, comboPadId (picker->from), comboPadId (picker->to));
        });

        ui::setupCombo (*picker, picker->from, pairChanged);
        ui::setupCombo (*picker, picker->to, pairChanged);
        ui::setupLabel (*picker, picker->arrow, ko ("→"), ui::Text::hint);
        picker->arrow.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*picker);
    }

    padsButton.onClick = [this] { showPadsMenu(); };
    ui::noFocus (padsButton);
    addAndMakeVisible (padsButton);

    ui::setupSlider (*this, velocitySlider, 0.05, 1.0, 0.01, 1.0);
    ui::setupSlider (*this, accentSlider, 0.0, 8.0, 1.0, 0.0, {}, 0);
    ui::setupSlider (*this, softSlider, 0.1, 1.0, 0.01, 0.8);
    ui::setupSlider (*this, gapSlider, 10.0, 250.0, 1.0, 85.0, "ms", 0);

    const auto bindSlider = [this] (juce::Slider& slider, const char* name, bool integer)
    {
        slider.onValueChange = [this, &slider, name, integer]
        {
            if (const auto index = currentBindingIndex(); ! updating && index >= 0)
            {
                session.getKeymapDocument().setBindingProperty (index, name, integer ? juce::var (juce::roundToInt (slider.getValue()))
                                                                                     : juce::var (slider.getValue()));
                session.markKeymapEdited();    // 마우스를 놓은 뒤에 저장한다
            }
        };
    };

    bindSlider (velocitySlider, "velocity", false);
    bindSlider (accentSlider, "accentEvery", true);
    bindSlider (softSlider, "softVelocity", false);
    bindSlider (gapSlider, "gapMs", false);

    // 다 적고 엔터나 Esc를 누르면 커서를 칸 밖으로 내보낸다. 커서가 입력 칸에 있는 동안에는 연주가 멈추기 때문이다.
    // 엔터 없이 다른 키나 다른 동작 탭을 골라도 적던 것은 그 줄에 들어간다 (selectKey, 탭 버튼).
    stepsEditor.onReturnKey = [this] { commitSteps(); stepsEditor.giveAwayKeyboardFocus(); };
    stepsEditor.onEscapeKey = [this] { stepsEditor.giveAwayKeyboardFocus(); };
    stepsEditor.onFocusLost = [this] { commitSteps(); };
    stepsEditor.setFont (ui::monoFont (ui::type::body));
    addAndMakeVisible (stepsEditor);

    struct RowSpec
    {
        RowId id;
        const char* caption;
        const char* tip;    // 마우스를 올렸을 때 보일 설명. 없으면 nullptr
        juce::Component* control;
    };

    const RowSpec rowSpecs[] = {
        { RowId::action, "동작", nullptr, &actionCombo },
        { RowId::pad, "패드", nullptr, &padCombo },
        { RowId::pads, "함께 칠 패드", "같은 키로 겹쳐 칠 패드", &padsButton },
        { RowId::velocity, "세기", nullptr, &velocitySlider },
        { RowId::stroke, "타격 방식", nullptr, &strokeCombo },
        { RowId::rate, "반복 간격", nullptr, &rateCombo },
        { RowId::accent, "악센트 주기", "몇 번째마다 세게 · 0은 첫 타만", &accentSlider },
        { RowId::soft, "나머지 세기", "악센트가 아닌 타의 세기 (악센트 대비)", &softSlider },
        { RowId::gap, "두 타 사이 간격", nullptr, &gapSlider },
        { RowId::steps, "패턴", "X 세게 · x 보통 · o 약하게 · . 쉼 · | 마디선", &stepsEditor },
        { RowId::division, "한 박을 나누는 수", nullptr, &divisionCombo },
        { RowId::pressPad, "누를 때 칠 패드", nullptr, &pressPadCombo },
        { RowId::releasePad, "뗄 때 칠 패드", nullptr, &releasePadCombo },
        { RowId::heldSwap, "누르는 동안 바꿔 칠 패드", nullptr, &heldSwap },
        { RowId::releasedSwap, "뗀 동안 바꿔 칠 패드", nullptr, &releasedSwap },
        { RowId::splashPad, "빨리 떼면 칠 패드", "밟았다 금방 떼면 칠 패드 · 풋 스플래시", &splashPadCombo },
    };

    static_assert (std::size (rowSpecs) == static_cast<std::size_t> (RowId::count), "편집 항목마다 RowSpec이 하나씩 있어야 한다");

    for (const auto& spec : rowSpecs)
    {
        auto& target = row (spec.id);
        ui::setupLabel (*this, target.caption, ko (spec.caption), ui::Text::caption);
        target.control = spec.control;

        if (spec.tip != nullptr)
        {
            target.caption.setTooltip (ko (spec.tip));

            if (auto* client = dynamic_cast<juce::SettableTooltipClient*> (target.control))
                client->setTooltip (ko (spec.tip));
        }
    }

    // 버튼 종류: 지우는 일은 위험 표시
    ui::setButtonKind (removeButton, ui::ButtonKind::danger);

    session.addChangeListener (this);
    rebuild();

    pedalConnected = session.isPedalConnected();
    updatePedalStatus();
}

KeysPage::~KeysPage()
{
    session.cancelKeyCapture();
    session.endPedalLearning (false);
    session.removeChangeListener (this);
}

void PedalBanner::paint (juce::Graphics& g)
{
    // 밑의 키가 비치지 않게 바탕부터 칠하고, 고른 면과 밝은 테두리(편집 중인 칸과 같은 onLine)로 모드를 보인다.
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat();
    const auto radius = juce::jmin (t.radius.card, area.getHeight() * 0.5f);

    g.setColour (t.select);
    g.fillRoundedRectangle (area, radius);
    g.setColour (t.onLine);
    g.drawRoundedRectangle (area.reduced (0.5f), radius, 1.0f);
}

//==============================================================================
void MenuBoxButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    // 콤보 상자와 같은 모양: field 면, line 테두리, 글자 왼쪽, ▾ 오른쪽
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat();
    const auto enabled = isEnabled();

    g.setColour (enabled ? t.field : t.disabledFill);
    g.fillRoundedRectangle (area, t.radius.control);

    if (enabled && (highlighted || down))
    {
        g.setColour (down ? t.pressed : t.hover);
        g.fillRoundedRectangle (area, t.radius.control);
    }

    g.setColour (t.line);
    g.drawRoundedRectangle (area.reduced (0.5f), t.radius.control, 1.0f);

    auto inner = getLocalBounds().reduced (10, 0);
    ui::icons::draw (g, ui::Icon::chevronDown, inner.removeFromRight (16).toFloat().withSizeKeepingCentre (14.0f, 14.0f), enabled ? t.muted : t.disabledText);
    inner.removeFromRight (6);
    g.setColour (enabled ? t.text : t.disabledText);
    g.setFont (ui::font (ui::type::body));
    ui::drawTextLine (g, getButtonText(), inner);
}

void PedalBanner::resized()
{
    auto area = getLocalBounds().reduced (ui::space::large, 0);
    const auto buttons = area.withSizeKeepingCentre (area.getWidth(), ui::space::control);

    doneButton.setBounds (buttons.withLeft (buttons.getRight() - 72));
    cancelButton.setBounds (doneButton.getBounds().translated (-72 - ui::space::tight, 0));
    area.setRight (cancelButton.getX() - ui::space::large);

    text.setBounds (area.removeFromLeft (juce::jmin (area.getWidth() / 2, ui::textWidth (text) + ui::space::xlarge)));
    keys.setBounds (area);
}

//==============================================================================
DocumentBar::Source KeysPage::makeDocumentSource()
{
    DocumentBar::Source source;
    source.noun = ko ("키 배열");
    source.names = [this] { return session.getKeymapNames(); };
    source.current = [this] { return session.getKeymapName(); };
    source.select = [this] (const juce::String& name) { return session.selectKeymap (name); };
    source.label = [this] (const juce::String& file) { return readDocumentName (session.getKeymapsFolder().getChildFile (file + ".json")); };
    source.copyName = [this]
    {
        const auto name = session.getKeymapDocument().getName();
        return (name.isNotEmpty() ? name : session.getKeymapName()) + ko (" 사본");
    };
    source.duplicate = [this] (const juce::String& name) { return session.duplicateKeymap (name); };
    source.displayName = [this] { return session.getKeymapDocument().getName(); };
    source.renameNote = ko ("목록과 상태 줄에 보일 이름을 적으세요. 파일 이름은 그대로입니다.");
    source.rename = [this] (const juce::String& name)
    {
        session.getKeymapDocument().setName (name);
        commit();
    };
    source.file = [this] { return session.getKeymapFile(); };
    source.restore = [this] (const juce::File& backup) { return session.restoreKeymapBackup (backup); };
    source.backups = &session.getBackups();
    source.replaceText = [this] (const juce::String& text) { return session.replaceKeymapText (text); };
    source.flush = [this]
    {
        commitSteps();    // 적던 패턴도 한 단계로 넣는다
        session.flushKeymapEdit();
    };
    return source;
}

void KeysPage::pageShown()
{
    updateShortcuts();
}

void KeysPage::pageHidden()
{
    session.setControlShortcuts (false);
}

void KeysPage::updateShortcuts()
{
    // Ctrl+Z 등을 누르는 동안 Z가 드럼을 치지 않게 한다. 키 배열이 Ctrl을 연주 키로 쓰면(심벌 멈춤 등)
    // Ctrl을 누른 채 친 키도 연주이므로 단축키를 받지 않는다. 되돌리기는 [↶] [↷]로 한다.
    const auto shortcuts = ! session.playsControlKeys();
    documents.setShortcutsShown (shortcuts);

    if (isVisible())
        session.setControlShortcuts (shortcuts);
}

void KeysPage::shortcutPressed (const juce::KeyPress& key)
{
    if (session.playsControlKeys())
        return;

    const auto control = key.getModifiers().isCtrlDown();
    const auto code = key.getKeyCode();

    if (control && (code == 'Z' || code == 'z'))
        key.getModifiers().isShiftDown() ? documents.redo() : documents.undo();
    else if (control && (code == 'Y' || code == 'y'))
        documents.redo();
}

void KeysPage::visibilityChanged()
{
    // 다른 화면으로 넘어가면 페달 등록과 키 지정을 그만둔다. 그대로 두면 다른 화면에서 누른 키가
    // 연주되지 않고, 키 지정이면 그 키가 키 배열에 몰래 더해진다.
    if (! isVisible())
    {
        session.endPedalLearning (false);
        session.cancelKeyCapture();
    }
}

void KeysPage::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();

    // 칩: field 면 + 테두리. 페달 칩에는 연결 상태 점
    const auto drawChip = [&g, &t] (juce::Rectangle<int> area)
    {
        const auto chip = area.toFloat();
        g.setColour (t.field);
        g.fillRoundedRectangle (chip, t.radius.chip);
        g.setColour (t.line);
        g.drawRoundedRectangle (chip.reduced (0.5f), t.radius.chip, 1.0f);
    };

    if (heldLabel.isVisible() && ! heldChip.isEmpty())
        drawChip (heldChip);

    if (pedalLabel.isVisible() && ! pedalChip.isEmpty())
    {
        drawChip (pedalChip);
        const auto chip = pedalChip.toFloat();
        g.setColour (pedalConnected ? t.good : t.warning);
        g.fillEllipse (chip.getX() + 10.0f, chip.getCentreY() - 3.5f, 7.0f, 7.0f);
    }

    ui::fillPanel (g, editorPanel);
}

void KeysPage::resized()
{
    auto area = getLocalBounds();

    //==============================================================================
    // 윗줄: [키 배열 목록] [복제] [백업] [⋯] [↶] [↷]  [누른 키 따라가기]  ……  [동시 입력 3 · 최대 3 ↺] [● 페달 상태] [페달]
    auto top = area.removeFromTop (ui::space::control);
    documents.setBounds (top.removeFromLeft (juce::jmin (documents.getIdealWidth(), top.getWidth())));
    top.removeFromLeft (ui::space::large);

    const auto pedalWidth = ui::idealButtonWidth (pedalButton);
    pedalButton.setBounds (top.removeFromRight (pedalWidth));
    top.removeFromRight (ui::space::small);

    // 칩 둘: 페달 상태("연결됨 · 약 8ms")와 동시 입력("동시 입력 3 · 최대 3 ↺"). 좁으면 차례로 줄인다:
    // 동시 입력을 "3 · 최대 3"으로 → 페달 상태를 "연결됨"으로 (나머지는 툴팁) → 동시 입력 칩을 뺀다. 누른 키 따라가기는 남긴다.
    const auto followWidth = ui::idealButtonWidth (followButton) + 4;
    const auto captionFont = ui::font (ui::type::caption);
    const auto longWidth = ui::textWidth (captionFont, ko ("동시 입력 0 · 최대 00")) + 16 + ui::space::control;
    const auto shortWidth = ui::textWidth (captionFont, ko ("0 · 최대 00")) + 16 + ui::space::control;

    const auto pedalShown = pedalLabel.isVisible();
    const auto briefPedal = shownChip.upToFirstOccurrenceOf (ui::separator(), false, false);
    const auto pedalWidthOf = [&] (const juce::String& text) { return pedalShown ? ui::textWidth (pedalLabel.getFont(), text) + 30 + ui::space::small : 0; };
    const auto fits = [&] (int pedalChipWidth, int heldChipWidth)
    {
        return top.getWidth() >= pedalChipWidth + followWidth + ui::space::large + heldChipWidth + ui::space::small;
    };

    auto pedalText = shownChip;
    auto shortChip = false;

    if (! fits (pedalWidthOf (shownChip), longWidth))
    {
        shortChip = true;

        if (! fits (pedalWidthOf (shownChip), shortWidth))
            pedalText = briefPedal;
    }

    const auto heldWidth = shortChip ? shortWidth : longWidth;
    const auto heldShown = fits (pedalWidthOf (pedalText), heldWidth);

    pedalChip = {};

    if (pedalShown)
    {
        pedalLabel.setText (pedalText, juce::dontSendNotification);
        pedalChip = top.removeFromRight (juce::jmin (ui::textWidth (pedalLabel) + 30, juce::jmax (0, top.getWidth() - followWidth)));
        pedalLabel.setBounds (pedalChip.withTrimmedLeft (22).withTrimmedRight (6));
        top.removeFromRight (ui::space::small);
    }

    if (shortChip != heldShort)
    {
        heldShort = shortChip;
        updateHeldText();
    }

    heldLabel.setVisible (heldShown);
    resetHeldButton.setVisible (heldShown);
    heldChip = {};

    if (heldShown)
    {
        heldChip = top.removeFromRight (heldWidth);
        auto chip = heldChip.reduced (2);
        resetHeldButton.setBounds (chip.removeFromRight (chip.getHeight()));
        heldLabel.setBounds (chip.withTrimmedLeft (6));
        top.removeFromRight (ui::space::small);
    }

    followButton.setBounds (top.removeFromLeft (juce::jmin (followWidth, top.getWidth())));

    area.removeFromTop (ui::space::medium);

    //==============================================================================
    // 키보드는 폭에 맞추되, 편집 칸이 들어갈 높이는 남긴다.
    constexpr int editorMinHeight = ui::space::large + ui::space::control + ui::space::large
                                    + 3 * (rowCaptionHeight + ui::space::control) + 2 * ui::space::small + ui::space::large;
    const auto keyboardHeight = juce::jmin (KeyboardView::heightForWidth (area.getWidth()),
                                            juce::jmax (150, area.getHeight() - editorMinHeight - ui::space::medium));
    keyboard.setBounds (area.removeFromTop (keyboardHeight));

    // 페달 등록 띠는 기능 키 줄에
    banner.setBounds (keyboard.getFunctionRowArea().translated (keyboard.getX(), keyboard.getY()));

    area.removeFromTop (ui::space::medium);
    editorPanel = area;

    auto editor = area.reduced (ui::space::large);
    titleArea = editor.removeFromTop (ui::space::control);
    editor.removeFromTop (ui::space::large);
    fieldsArea = editor;

    layoutEditor();
}

void KeysPage::layoutEditor()
{
    //==============================================================================
    // 제목 줄: [D] [동작 1|동작 2] [동작 추가] [삭제]  ……  빠른 지정 [패드] [키 지정]
    auto title = titleArea;

    quickButton.setBounds (title.removeFromRight (juce::jmax (80, ui::idealButtonWidth (quickButton))));
    title.removeFromRight (ui::space::tight);
    quickPadCombo.setBounds (title.removeFromRight (150));
    title.removeFromRight (ui::space::small);
    quickCaption.setBounds (title.removeFromRight (ui::textWidth (quickCaption) + 4));
    title.removeFromRight (ui::space::large);

    keyTitle.setBounds (title.removeFromLeft (juce::jmin (title.getWidth() / 3, ui::textWidth (keyTitle) + ui::space::large)));

    for (auto* slot : slotButtons)
        if (slot->isVisible())
            slot->setBounds (title.removeFromLeft (64));

    if (! slotButtons.isEmpty() && slotButtons.getFirst()->isVisible())
        title.removeFromLeft (ui::space::large);

    addButton.setBounds (title.removeFromLeft (ui::idealButtonWidth (addButton)));
    title.removeFromLeft (ui::space::tight);
    removeButton.setBounds (title.removeFromLeft (ui::idealButtonWidth (removeButton)));

    //==============================================================================
    // 보이는 항목을 세 칸짜리 격자에 차례로 놓는다.
    const auto area = fieldsArea;
    constexpr int columns = 3;
    constexpr int rowPitch = rowCaptionHeight + ui::space::control + ui::space::small;
    const auto cellWidth = (area.getWidth() + ui::space::large) / columns;
    auto index = 0;

    for (auto& row : rows)
    {
        row.caption.setVisible (row.shown);
        row.control->setVisible (row.shown);

        if (! row.shown)
            continue;

        auto cell = juce::Rectangle<int> (area.getX() + (index % columns) * cellWidth,
                                          area.getY() + (index / columns) * rowPitch,
                                          cellWidth - ui::space::large, rowPitch);
        row.caption.setBounds (cell.removeFromTop (rowCaptionHeight));
        row.control->setBounds (cell.removeFromTop (ui::space::control));
        ++index;
    }

    // 동작이 없으면 가운데에 한 줄과 버튼
    const auto empty = index == 0;
    emptyHint.setVisible (empty);
    emptyAddButton.setVisible (empty && selectedKey != hvd::invalidKey);

    auto centre = area.withSizeKeepingCentre (area.getWidth(), 22 + ui::space::medium + ui::space::control);

    if (! emptyAddButton.isVisible())
        centre = area.withSizeKeepingCentre (area.getWidth(), 22);

    emptyHint.setBounds (centre.removeFromTop (22));
    centre.removeFromTop (ui::space::medium);
    emptyAddButton.setBounds (centre.withSizeKeepingCentre (ui::idealButtonWidth (emptyAddButton), ui::space::control));
}

//==============================================================================
juce::String KeysPage::padName (const juce::String& padId) const
{
    if (const auto* kit = session.getKit())
        if (const auto index = kit->findPad (padId.toStdString()); index >= 0)
            return fromUtf8 (kit->pads[static_cast<std::size_t> (index)].name);

    // 킷에서 지운 패드를 가리키는 키는 내부 이름 대신 이렇게 보인다.
    return padIds.contains (padId) ? padId : ko ("없는 패드");
}

KeysPage::Description KeysPage::describe (int index) const
{
    const auto& keymap = session.getKeymapDocument();
    const auto binding = keymap.getBinding (index);
    const auto action = binding["action"].toString();

    if (action.isEmpty() || action == "hit")
    {
        juce::StringArray names;

        for (const auto& pad : keymap.getBindingPads (index))
            names.add (padName (pad));

        const auto stroke = binding["stroke"].toString();
        juce::String tag;

        if (stroke == "repeat")        tag = ko ("반복");
        else if (stroke == "buzz")     tag = ko ("버즈");    // 버즈 롤 (악보의 "롤"과 다른 것)
        else if (stroke == "double")   tag = ko ("더블");
        else if (stroke == "flam")     tag = ko ("플램");
        else if (stroke == "drag")     tag = ko ("드래그");
        else if (stroke == "pattern")  tag = ko ("패턴");
        else if (stroke == "downUp")   tag = ko ("뗌");
        else if (json::numberOr (binding["velocity"], 1.0) < 0.6)    tag = ko ("약");    // 약하게 치는 키

        return { names.isEmpty() ? ko ("패드 없음") : names.joinIntoString ("+"), tag };
    }

    if (action == "choke")      return { ko ("멈춤"), {} };
    if (action == "accent")     return { ko ("악센트"), {} };
    if (action == "ghost")      return { ko ("고스트"), {} };
    if (action == "pedal")
    {
        // 누를 때 소리를 내는 페달은 그 패드 이름으로 보인다 (하이햇 페달 등).
        const auto pads = keymap.getBindingPads (index);
        return { pads.isEmpty() ? ko ("페달") : padName (pads[0]), {} };
    }

    if (action == "tapTempo")   return { ko ("탭 템포"), {} };
    if (action == "metronome")  return { ko ("메트로놈"), {} };

    return { action, {} };
}

void KeysPage::fillPadCombo (juce::ComboBox& combo, bool withNone) const
{
    combo.clear (juce::dontSendNotification);

    if (withNone)
        combo.addItem (ko ("없음"), 1);

    for (int i = 0; i < padIds.size(); ++i)
        combo.addItem (padName (padIds[i]), i + 2);
}

juce::String KeysPage::comboPadId (const juce::ComboBox& combo) const
{
    return padIds[combo.getSelectedId() - 2];    // 범위를 벗어나면 빈 문자열
}

int KeysPage::currentBindingIndex() const
{
    if (selectedKey == hvd::invalidKey || selectedKey >= bindingsByKey.size())
        return -1;

    const auto& list = bindingsByKey[selectedKey];
    return juce::isPositiveAndBelow (selectedSlot, static_cast<int> (list.size())) ? list[static_cast<std::size_t> (selectedSlot)] : -1;
}

//==============================================================================
void KeysPage::rebuild()
{
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);
        shownDocuments = session.getDocumentsSerial();

        documents.refresh();

        padIds = session.getKitDocument().getPadIds();

        const auto quickPad = comboPadId (quickPadCombo);
        fillPadCombo (quickPadCombo, false);
        quickPadCombo.setSelectedId (juce::jmax (0, padIds.indexOf (quickPad)) + 2, juce::dontSendNotification);

        fillPadCombo (padCombo, false);
        for (auto* combo : { &pressPadCombo, &releasePadCombo, &splashPadCombo, &heldSwap.from, &heldSwap.to, &releasedSwap.from, &releasedSwap.to })
            fillPadCombo (*combo, true);

        // 킷에 없는 패드를 가리키면 아무것도 고르지 않은 채 이렇게 보인다.
        for (auto* combo : { &padCombo, &pressPadCombo, &releasePadCombo, &splashPadCombo, &heldSwap.from, &heldSwap.to, &releasedSwap.from, &releasedSwap.to })
            combo->setTextWhenNothingSelected (ko ("없는 패드"));

        // 키마다 지정된 줄을 모은다.
        const auto& document = session.getKeymapDocument();
        bindingsByKey.assign (hvd::numKeyCodes, {});

        for (int i = 0; i < document.getNumBindings(); ++i)
            if (const auto key = hvd::keyFromName (document.getBinding (i)["key"].toString().toStdString()))
                bindingsByKey[*key].push_back (i);

        std::vector<KeyboardView::Cap> caps (hvd::numKeyCodes);

        for (std::size_t code = 0; code < hvd::numKeyCodes; ++code)
        {
            const auto& list = bindingsByKey[code];

            if (list.empty())
                continue;

            const auto action = document.getBinding (list.front())["action"].toString();
            const auto pads = document.getBindingPads (list.front());

            const auto first = describe (list.front());
            caps[code].text = first.text;
            caps[code].tag = first.tag;
            caps[code].count = static_cast<int> (list.size());

            juce::StringArray all;

            for (const auto index : list)
                all.add (describe (index).full());

            caps[code].tip = all.joinIntoString (", ");
            caps[code].colour = ((action.isEmpty() || action == "hit") && padIds.contains (pads[0])) ? ui::padColour (pads[0]) : ui::theme().otherPad;
        }

        keyboard.setCaps (std::move (caps));
    }

    showBinding();
    updateShortcuts();    // Ctrl을 연주 키로 지정하거나 뺐을 수 있다
}

void KeysPage::selectKey (hvd::KeyCode key)
{
    if (! KeyboardView::hasKey (key))
        return;

    commitSteps();    // 적던 패턴은 키를 바꾸기 전에 그 줄에 넣는다
    selectedKey = key;
    selectedSlot = 0;
    keyboard.setSelected (key);
    showBinding();
}

void KeysPage::showBinding()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);

    const auto hasKey = selectedKey != hvd::invalidKey;
    const auto count = hasKey ? static_cast<int> (bindingsByKey[selectedKey].size()) : 0;
    selectedSlot = juce::jlimit (0, juce::jmax (0, count - 1), selectedSlot);

    keyTitle.setText (hasKey ? fromUtf8 (hvd::keyLabel (selectedKey)) : juce::String(), juce::dontSendNotification);
    keyTitle.setTooltip (hasKey ? fromUtf8 (hvd::keyName (selectedKey)) : juce::String());

    // 한 키에 동작이 여럿이면 동작마다 탭을 둔다.
    while (slotButtons.size() < count)
    {
        const auto index = slotButtons.size();
        auto* slot = slotButtons.add (new juce::TextButton());
        ui::setupButton (*this, *slot, ko ("동작 ") + juce::String (index + 1), [this, index]
        {
            commitSteps();
            selectedSlot = index;
            showBinding();
        });
        ui::setButtonKind (*slot, ui::ButtonKind::segment);
    }

    while (slotButtons.size() > count)
        slotButtons.removeLast();

    for (int i = 0; i < slotButtons.size(); ++i)
    {
        auto* slot = slotButtons[i];
        slot->setToggleState (i == selectedSlot, juce::dontSendNotification);
        slot->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < count - 1 ? juce::Button::ConnectedOnRight : 0));
        slot->setVisible (count > 1);
    }

    addButton.setEnabled (hasKey && ! padIds.isEmpty());
    emptyAddButton.setEnabled (addButton.isEnabled());
    addButton.setVisible (count > 0);
    removeButton.setVisible (count > 0);

    emptyHint.setText (hasKey ? ko ("동작 없음") : ko ("키를 누르거나 클릭하세요"), juce::dontSendNotification);

    for (auto& row : rows)
        row.shown = false;

    const auto previousStepsLine = std::exchange (stepsLine, -1);
    const auto& keymap = session.getKeymapDocument();

    if (const auto line = currentBindingIndex(); keymap.getBinding (line).isObject())
    {
        const auto binding = keymap.getBinding (line);
        const auto action = binding["action"].toString().isEmpty() ? juce::String ("hit") : binding["action"].toString();
        const auto pads = keymap.getBindingPads (line);

        actionCombo.setSelectedItemIndex (indexOfChoice (actions, action), juce::dontSendNotification);
        showChoiceTip (actionCombo, actions, indexOfChoice (actions, action));
        row (RowId::action).shown = true;

        if (action == "hit")
        {
            const auto stroke = binding["stroke"].toString().isEmpty() ? juce::String ("single") : binding["stroke"].toString();

            padCombo.setSelectedId (padIds.contains (pads[0]) ? padIds.indexOf (pads[0]) + 2 : 0, juce::dontSendNotification);

            juce::StringArray extra;

            for (int i = 1; i < pads.size(); ++i)
                extra.add (padName (pads[i]));

            row (RowId::pads).caption.setText (ko ("함께 칠 패드"), juce::dontSendNotification);
            row (RowId::pads).caption.setTooltip (ko ("같은 키로 겹쳐 칠 패드"));
            padsButton.setTooltip (row (RowId::pads).caption.getTooltip());
            padsButton.setButtonText (extra.isEmpty() ? ko ("없음") : extra.joinIntoString (", "));

            velocitySlider.setValue (json::numberOr (binding["velocity"], 1.0), juce::dontSendNotification);
            strokeCombo.setSelectedItemIndex (indexOfChoice (strokes, stroke), juce::dontSendNotification);
            showChoiceTip (strokeCombo, strokes, indexOfChoice (strokes, stroke));

            for (const auto id : { RowId::pad, RowId::pads, RowId::velocity, RowId::stroke })
                row (id).shown = true;

            if (stroke == "repeat")
            {
                showRate (binding, false);
                accentSlider.setValue (juce::jmax (0.0, json::numberOr (binding["accentEvery"], 0.0)), juce::dontSendNotification);
                softSlider.setValue (json::numberOr (binding["softVelocity"], 0.8), juce::dontSendNotification);
                row (RowId::rate).shown = row (RowId::accent).shown = row (RowId::soft).shown = true;
            }
            else if (stroke == "buzz")
            {
                showRate (binding, true);    // 버즈 롤도 같은 간격 항목을 쓴다
                row (RowId::rate).shown = true;
            }
            else if (stroke == "double" || stroke == "flam" || stroke == "drag")
            {
                gapSlider.setValue (json::numberOr (binding["gapMs"], hvd::defaultGapMs (stroke.toStdString())), juce::dontSendNotification);

                // 더블과 플램은 박으로 적은 간격("gap")이 있으면 그것을 쓴다 (드래그는 밀리초만). 그때 슬라이더는 소리를 바꾸지 못한다.
                const auto beats = stroke != "drag" ? binding["gap"].toString() : juce::String();
                gapSlider.setEnabled (beats.isEmpty());
                gapSlider.setTooltip (beats.isEmpty() ? juce::String() : ko ("파일에 적힌 박 간격 ") + beats + ko (" 사용 중"));
                row (RowId::gap).caption.setTooltip (gapSlider.getTooltip());
                row (RowId::gap).shown = true;
            }
            else if (stroke == "pattern")
            {
                // 적는 중이면(커서가 칸에 있으면) 같은 줄의 글을 덮지 않는다.
                if (! (stepsEditor.hasKeyboardFocus (false) && line == previousStepsLine))
                    stepsEditor.setText (binding["steps"].toString(), false);

                stepsLine = line;
                stepsKeyName = binding["key"].toString();
                showDivision (json::numberOr (binding["division"], 4.0));
                row (RowId::steps).shown = row (RowId::division).shown = true;
            }
        }
        else if (action == "choke")
        {
            juce::StringArray names;

            for (const auto& pad : pads)
                names.add (padName (pad));

            row (RowId::pads).caption.setText (ko ("멈출 패드"), juce::dontSendNotification);
            row (RowId::pads).caption.setTooltip (ko ("이 키를 누르면 소리를 멈출 패드"));
            padsButton.setTooltip (row (RowId::pads).caption.getTooltip());
            padsButton.setButtonText (names.isEmpty() ? ko ("없음") : names.joinIntoString (", "));
            row (RowId::pads).shown = true;
        }
        else if (action == "pedal")
        {
            // 콤보의 번호: 1은 없음, 패드는 순서 + 2. 킷에 없는 패드면 아무것도 고르지 않는다 ("없는 패드").
            const auto selectPad = [this] (juce::ComboBox& combo, const juce::String& padId)
            {
                combo.setSelectedId (padId.isEmpty() ? 1 : (padIds.contains (padId) ? padIds.indexOf (padId) + 2 : 0), juce::dontSendNotification);
            };

            const auto showPair = [&selectPad] (PadSwapPicker& picker, const juce::var& swaps)
            {
                juce::String from, to;

                if (const auto* swap = swaps.getDynamicObject(); swap != nullptr && swap->getProperties().size() > 0)
                {
                    from = swap->getProperties().getName (0).toString();
                    to = swap->getProperties().getValueAt (0).toString();
                }

                selectPad (picker.from, from);
                selectPad (picker.to, to);
            };

            selectPad (pressPadCombo, pads[0]);
            selectPad (releasePadCombo, binding["releasePad"].toString());
            selectPad (splashPadCombo, binding["splash"].toString());
            showPair (heldSwap, binding["swap"]);
            showPair (releasedSwap, binding["releasedSwap"]);

            for (const auto id : { RowId::pressPad, RowId::releasePad, RowId::heldSwap, RowId::releasedSwap, RowId::splashPad })
                row (id).shown = true;
        }
    }

    layoutEditor();
    repaint();
}

void KeysPage::showRate (const juce::var& binding, bool buzz)
{
    // 코어(Mapping.cpp repeatInterval)와 같은 순서로 읽는다: 박 표기, 밀리초, 기본값.
    // 목록에 없는 박과 밀리초 간격은 그 값을 항목으로 잠깐 넣어 보인다. 목록에서 고르면 박 표기로 바뀐다.
    rateCombo.clear (juce::dontSendNotification);
    fillChoices (rateCombo, rates);

    const auto rate = binding["rate"].toString();
    const auto intervalMs = json::numberOr (binding["intervalMs"], 0.0);
    juce::String written;

    if (rate.isNotEmpty())
    {
        if (const auto index = indexOfChoice (rates, rate); index >= 0)
        {
            rateCombo.setSelectedItemIndex (index, juce::dontSendNotification);
            return;
        }

        written = rate;
    }
    else if (intervalMs > 0.0 || buzz)
    {
        written = ui::formatMs (static_cast<float> (intervalMs > 0.0 ? intervalMs : defaultBuzzIntervalMs));
    }
    else
    {
        rateCombo.setSelectedItemIndex (indexOfChoice (rates, "1/16"), juce::dontSendNotification);
        return;
    }

    rateCombo.addItem (written, writtenValueId);
    rateCombo.setSelectedId (writtenValueId, juce::dontSendNotification);
}

void KeysPage::showDivision (double division)
{
    divisionCombo.clear (juce::dontSendNotification);

    for (const auto value : divisions)
        divisionCombo.addItem (juce::String (value), value);

    if (const auto rounded = juce::roundToInt (division);
        juce::approximatelyEqual (division, static_cast<double> (rounded)) && std::find (std::begin (divisions), std::end (divisions), rounded) != std::end (divisions))
    {
        divisionCombo.setSelectedId (rounded, juce::dontSendNotification);
        return;
    }

    divisionCombo.addItem (juce::String (division), writtenValueId);
    divisionCombo.setSelectedId (writtenValueId, juce::dontSendNotification);
}

void KeysPage::commitSteps()
{
    // 칸을 채운 줄에 적는다. 그 사이 고른 키가 바뀌었어도(포커스를 잃었다는 알림은 늦게 온다) 그 줄이다.
    auto& keymap = session.getKeymapDocument();
    const auto line = keymap.getBinding (stepsLine);

    if (updating || ! line.isObject() || line["key"].toString() != stepsKeyName)
        return;

    // 쉼(. -), 마디선(|), 빈칸은 그대로 둔다. 코어가 읽지 않는 글자만 뺀다.
    const auto steps = stepsEditor.getText().retainCharacters ("Xxo.-| ").trim();

    if (steps.containsAnyOf ("Xxo.-") && steps != line["steps"].toString())
    {
        keymap.setBindingProperty (stepsLine, "steps", steps);
        commit();
    }
}

void KeysPage::commit()
{
    // 화면은 고친 문서로 바로 다시 그리고, 파일은 Session이 마우스를 놓은 뒤에 저장해 적용한다 (그때 한 번 더 그린다).
    session.markKeymapEdited();
    rebuild();
}

//==============================================================================
void KeysPage::addBinding()
{
    if (selectedKey == hvd::invalidKey || padIds.isEmpty())
        return;

    const auto quickPad = comboPadId (quickPadCombo);
    session.getKeymapDocument().addBinding (makeHitBinding (selectedKey, quickPad.isNotEmpty() ? quickPad : padIds[0]));

    selectedSlot = static_cast<int> (bindingsByKey[selectedKey].size());    // 새 동작은 이 키의 마지막에 온다
    commit();
}

void KeysPage::removeBinding()
{
    if (const auto index = currentBindingIndex(); index >= 0)
    {
        session.keepKeymapBackup();
        session.getKeymapDocument().removeBinding (index);
        selectedSlot = 0;
        commit();
    }
}

//==============================================================================
void KeysPage::pedalButtonClicked()
{
    // 등록하는 중이면 마친다.
    if (session.isPedalLearning())
    {
        if (session.endPedalLearning (true))
        {
            pedalConnected = true;
            selectKey (hvd::pedalKey (0));
        }

        updatePedalStatus();
        return;
    }

    if (session.getPedal().device.isEmpty())
    {
        startPedalLearning();
        return;
    }

    juce::PopupMenu menu;
    menu.addItem (1, ko ("다시 등록"));
    menu.addItem (2, ko ("등록 삭제"));

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pedalButton),
                        [this] (int result)
                        {
                            if (result == 1)
                            {
                                startPedalLearning();
                            }
                            else if (result == 2)
                            {
                                // 다시 쓰려면 스위치를 하나씩 밟아 다시 등록해야 하므로 묻는다.
                                ui::confirm (this, ko ("페달 등록 삭제"), ko ("풋스위치 등록을 지웁니다. 다시 쓰려면 다시 등록해야 합니다."),
                                             ko ("삭제"), [this]
                                             {
                                                 session.setPedal ({});
                                                 pedalConnected = false;
                                                 updatePedalStatus();
                                             }, true);
                            }
                        });
}

void KeysPage::startPedalLearning()
{
    session.cancelKeyCapture();
    session.beginPedalLearning();
    updatePedalStatus();
}

void KeysPage::updatePedalStatus()
{
    auto learning = session.isPedalLearning();

    if (learning)
    {
        auto cancelled = false;
        const auto learned = session.getPedalLearning (cancelled);

        if (cancelled)
        {
            session.endPedalLearning (false);
            learning = false;
        }
        else
        {
            // 밟은 스위치를 차례로 보인다: 1 F13   2 F14
            juce::String keys;

            for (std::size_t i = 0; i < learned.keys.size(); ++i)
                keys << (i > 0 ? "     " : "") << juce::String (static_cast<int> (i) + 1) << "  " << fromUtf8 (hvd::keyLabel (learned.keys[i]));

            banner.keys.setText (keys, juce::dontSendNotification);

            // 밟은 스위치가 없으면 마칠 것이 없다. 그대로 마치면 예전 등록이 남아 된 것처럼 보인다.
            const auto stepped = ! learned.keys.empty() && learned.device.isNotEmpty();
            banner.doneButton.setEnabled (stepped);
            banner.doneButton.setTooltip (stepped ? juce::String() : ko ("스위치를 밟으면 켜짐"));
        }
    }

    const auto& pedal = session.getPedal();
    const auto registered = pedal.device.isNotEmpty();
    juce::String chip, tip;

    if (registered)
    {
        chip = pedalConnected ? ko ("연결됨") : ko ("연결 안 됨");
        tip = ko ("스위치 ") + juce::String (static_cast<int> (pedal.keys.size())) + ko ("개");

        if (pedalConnected)
        {
            const auto interval = intervalText (session.getReportInterval (true));
            chip << ui::separator() << interval;
            tip << ui::separator() << ko ("보고 간격 ") << interval;
        }
    }

    // 견주어 볼 수 있게 키보드의 것도 함께 적는다.
    if (const auto ofKeyboard = session.getReportInterval (false); ofKeyboard.enough)
        tip << (tip.isNotEmpty() ? ui::separator() : juce::String()) << ko ("키보드 보고 간격 ") << intervalText (ofKeyboard);

    pedalButton.setButtonText (registered ? ko ("페달") : ko ("페달 등록"));
    pedalButton.setTooltip (registered ? tip : ko ("풋스위치 등록 · 키보드와 따로 정하기"));
    pedalLabel.setText (chip, juce::dontSendNotification);
    pedalLabel.setTooltip (tip);

    // 등록하는 동안에는 키보드 위의 띠가 대신한다.
    const auto chipShown = registered && ! learning;
    const auto layoutChanged = chipShown != pedalLabel.isVisible() || chip != shownChip;

    pedalButton.setVisible (! learning);
    pedalLabel.setVisible (chipShown);
    banner.setVisible (learning);
    shownChip = chip;

    if (layoutChanged)
    {
        resized();
        repaint();
    }
}

//==============================================================================
void KeysPage::startQuickAssign()
{
    if (session.isKeyCaptureArmed())
    {
        session.cancelKeyCapture();
        return;
    }

    session.endPedalLearning (false);

    const auto pad = comboPadId (quickPadCombo);

    if (pad.isEmpty())
        return;

    session.armKeyCapture ([this, pad] (hvd::KeyCode key)
    {
        if (key != 0x01)    // Esc: 그만둔다
            assignKey (key, pad);
    });
}

void KeysPage::assignKey (hvd::KeyCode key, const juce::String& pad)
{
    auto& keymap = session.getKeymapDocument();
    const auto lines = linesOfKey (keymap, key);

    const auto showLine = [this, key] (int slot)
    {
        selectedKey = key;
        keyboard.setSelected (key);
        selectedSlot = slot;
        commit();
    };

    // 동작이 없는 키는 새로 넣고, 패드 하나를 치는 줄 하나뿐인 키는 그 패드만 바꾼다 (세기와 주법은 그대로).
    if (lines.empty())
    {
        keymap.addBinding (makeHitBinding (key, pad));
        showLine (0);
        return;
    }

    if (const auto action = keymap.getBinding (lines.front())["action"].toString();
        lines.size() == 1 && (action.isEmpty() || action == "hit"))
    {
        keymap.setBindingPads (lines.front(), juce::StringArray (pad));
        showLine (0);
        return;
    }

    // 동작이 여럿이거나 패드 치기가 아니면 물어본다.
    auto* window = new juce::AlertWindow (ko ("키 지정"),
                                          fromUtf8 (hvd::keyLabel (key)) + ko (" 키에는 동작이 ") + juce::String (static_cast<int> (lines.size()))
                                              + ko ("개 있습니다. 모두 바꿀까요, 하나 더할까요?"),
                                          juce::MessageBoxIconType::QuestionIcon, this);
    window->addButton (ko ("바꾸기"), 1);
    window->addButton (ko ("더하기"), 2);
    window->addButton (ko ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<KeysPage> safe (this);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, key, pad] (int result)
    {
        if (safe == nullptr || result == 0)
            return;

        auto& document = safe->session.getKeymapDocument();
        const auto existing = linesOfKey (document, key);

        if (result == 1)
        {
            safe->session.keepKeymapBackup();    // 그 키의 동작을 모두 지운다

            for (auto it = existing.rbegin(); it != existing.rend(); ++it)
                document.removeBinding (*it);
        }

        document.addBinding (makeHitBinding (key, pad));
        safe->selectedKey = key;
        safe->keyboard.setSelected (key);
        safe->selectedSlot = result == 1 ? 0 : static_cast<int> (existing.size());
        safe->commit();
    }), true);
}

void KeysPage::showPadsMenu()
{
    const auto index = currentBindingIndex();

    if (index < 0)
        return;

    const auto& keymap = session.getKeymapDocument();
    const auto pads = keymap.getBindingPads (index);
    const auto action = keymap.getBinding (index)["action"].toString();
    const auto hit = action.isEmpty() || action == "hit";

    juce::PopupMenu menu;

    for (int i = 0; i < padIds.size(); ++i)
    {
        // 치기에서는 첫 패드를 "패드" 칸에서 고르므로 여기서는 끌 수 없다.
        const auto main = hit && pads.indexOf (padIds[i]) == 0;
        menu.addItem (i + 1, padName (padIds[i]), ! main, pads.contains (padIds[i]));
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&padsButton),
                        [this] (int result)
                        {
                            const auto target = currentBindingIndex();

                            if (result <= 0 || target < 0)
                                return;

                            auto& document = session.getKeymapDocument();
                            auto chosen = document.getBindingPads (target);
                            const auto id = padIds[result - 1];

                            if (chosen.contains (id))
                                chosen.removeString (id);
                            else
                                chosen.add (id);

                            document.setBindingPads (target, chosen);
                            commit();
                        });
}

void KeysPage::actionChanged()
{
    // 지울 항목과 처음 채울 값은 문서가 정한다 (KeymapDocument::setBindingAction).
    if (const auto index = currentBindingIndex(); index >= 0)
    {
        session.getKeymapDocument().setBindingAction (index, actions[juce::jmax (0, actionCombo.getSelectedItemIndex())].value, padIds);
        commit();
    }
}

void KeysPage::strokeChanged()
{
    if (const auto index = currentBindingIndex(); index >= 0)
    {
        session.getKeymapDocument().setBindingStroke (index, strokes[juce::jmax (0, strokeCombo.getSelectedItemIndex())].value);
        commit();
    }
}

//==============================================================================
void KeysPage::updateHeldText()
{
    heldLabel.setText ((heldShort ? juce::String() : ko ("동시 입력 ")) + juce::String (session.getHeldKeyCount())
                           + ko (" · 최대 ") + juce::String (session.getMaxHeldKeyCount()),
                       juce::dontSendNotification);
}

void KeysPage::tick()
{
    keyboard.refreshHeld();

    if (++tickCount % 6 == 0)
    {
        updateHeldText();

        // 키를 기다리는 동안 켜진 모양. 글이 길어지므로 제목 줄을 다시 놓는다.
        if (const auto armed = session.isKeyCaptureArmed(); armed != quickButton.getToggleState())
        {
            // 기다리는 동안 버튼은 [취소]가 되고, 할 일은 옆 글로 알린다.
            quickButton.setButtonText (armed ? ko ("취소") : ko ("키 지정"));
            quickButton.setTooltip (armed ? shortcuts::withKey (ko ("취소"), "Esc") : ko ("누른 뒤 칠 키를 누르기"));
            quickButton.setToggleState (armed, juce::dontSendNotification);
            quickCaption.setText (armed ? ko ("칠 키를 누르세요") : ko ("빠른 지정"), juce::dontSendNotification);
            layoutEditor();
        }

        // 페달이 꽂혀 있는지는 1초에 한 번쯤만 알아본다.
        if (tickCount % 60 == 0)
            pedalConnected = session.isPedalConnected();

        updatePedalStatus();
    }

    // 키보드의 키를 누르면 그 키를 고른다.
    if (const auto count = session.getKeyPressCount(); count != seenKeyPressCount)
    {
        seenKeyPressCount = count;

        if (followButton.getToggleState() && ! session.isKeyCaptureArmed() && session.getLastKey() != selectedKey)
            selectKey (session.getLastKey());
    }
}
