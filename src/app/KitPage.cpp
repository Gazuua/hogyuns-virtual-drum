#include "KitPage.h"

#include "KitLayout.h"
#include "SfzImport.h"
#include "core/KeyCode.h"
#include "core/PadKinds.h"

namespace
{

constexpr int captionHeight = 20;       // 조절 항목의 이름 줄
constexpr int valueBoxWidth = 72;       // 슬라이더 값 상자 ("×1.00", "+1.5 반음")
constexpr int cardGap = 12;             // 카드 사이
constexpr int headerHeight = 40;        // 오른쪽 칸의 머리줄
constexpr int dropHeight = 44;          // 끌어 놓는 자리
constexpr int arrowWidth = 40;          // 소리 넘기기 ‹ ›
constexpr int stageWidth = 960, stageHeight = 480;    // 무대 미리보기를 그리는 그림의 크기

// 카드 높이: 보통 / 줄였을 때
constexpr int soundFull = 204, soundCompact = 150;
constexpr int controlsFull = 152, controlsCompact = 100;
constexpr int mixerHeight = 48;
constexpr int samplesWithLayers = 108, samplesRow = 48;

/** 피치 값을 "0 반음", "+1.5 반음", "-2 반음" 꼴로. */
juce::String pitchText (double value)
{
    auto text = juce::String (value, 1);

    if (text.endsWith (".0"))
        text = text.dropLastCharacters (2);

    if (text == "-0")
        text = "0";

    return (value > 0.05 ? "+" : "") + text + ko (" 반음");
}

/** 팬을 말로: "가운데", "왼쪽 20", "오른쪽 100". */
juce::String panWords (double pan)
{
    const auto percent = juce::roundToInt (pan * 100.0);

    if (percent == 0)
        return ko ("가운데");

    return (percent < 0 ? ko ("왼쪽 ") : ko ("오른쪽 ")) + juce::String (std::abs (percent));
}

/** 목록을 나누는 악기 묶음. 크래시와 차이나는 한 묶음이다. */
int groupOf (const juce::String& padId)
{
    const auto instrument = hvd::instrumentOfPad (padId.toStdString());
    return instrument == hvd::Instrument::china ? static_cast<int> (hvd::Instrument::crash) : static_cast<int> (instrument);
}

/** 카드: card 면, 1px line 테두리, 반경 10. */
void fillCard (juce::Graphics& g, juce::Rectangle<int> area)
{
    if (area.isEmpty())
        return;

    const auto& t = ui::theme();
    g.setColour (t.card);
    g.fillRoundedRectangle (area.toFloat(), t.radius.card);
    g.setColour (t.line);
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), t.radius.card, 1.0f);
}

/** 키 이름표 하나 (field 면 + 테두리, 11px 굵게). 그린 폭을 돌려준다. */
int drawKeyChip (juce::Graphics& g, const juce::String& text, int x, int centreY, juce::Colour fill, juce::Colour edge, juce::Colour ink)
{
    const auto f = ui::font (ui::type::small, true);
    const auto width = ui::textWidth (f, text) + 12;
    const auto chip = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (centreY) - 10.0f, static_cast<float> (width), 20.0f);

    g.setColour (fill);
    g.fillRoundedRectangle (chip, 5.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (chip.reduced (0.5f), 5.0f, 1.0f);
    g.setColour (ink);
    g.setFont (f);
    g.drawText (text, chip, juce::Justification::centred, false);
    return width;
}

int keyChipWidth (const juce::String& text)
{
    return ui::textWidth (ui::font (ui::type::small, true), text) + 12;
}

} // namespace

//==============================================================================
void KitPage::SoundPicker::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat();
    const auto enabled = isEnabled();

    g.setColour (enabled ? t.field : t.disabledFill);
    g.fillRoundedRectangle (area, t.radius.chip);

    if (enabled && (highlighted || down))
    {
        g.setColour (down ? t.pressed : t.hover);
        g.fillRoundedRectangle (area, t.radius.chip);
    }

    g.setColour (t.line);
    g.drawRoundedRectangle (area.reduced (0.5f), t.radius.chip, 1.0f);

    auto inner = getLocalBounds().reduced (16, 0).withTrimmedRight (-2);
    const auto chevron = inner.removeFromRight (16).toFloat();
    ui::icons::draw (g, ui::Icon::chevronDown, chevron.withSizeKeepingCentre (16.0f, 16.0f), enabled ? t.muted : t.disabledText);
    inner.removeFromRight (ui::space::small);

    const auto twoLines = showsDetail();
    const auto titleFont = ui::font (twoLines ? ui::type::title : ui::type::body, twoLines);

    if (twoLines)
    {
        auto lines = inner.withSizeKeepingCentre (inner.getWidth(), 22 + 2 + 16);
        g.setColour (enabled ? t.text : t.disabledText);
        g.setFont (titleFont);
        ui::drawTextLine (g, title, lines.removeFromTop (22));
        lines.removeFromTop (2);
        g.setColour (enabled ? t.muted : t.disabledText);
        g.setFont (ui::font (ui::type::caption));
        ui::drawTextLine (g, detail, lines);
    }
    else
    {
        g.setColour (enabled ? t.text : t.disabledText);
        g.setFont (titleFont);
        ui::drawTextLine (g, title, inner);
    }
}

//==============================================================================
KitPage::KitPage (Session& sessionToUse)
    : session (sessionToUse),
      documents (makeDocumentSource())
{
    addAndMakeVisible (documents);
    documents.addMenuItem (ko ("ZIP 가져오기"), [this] { importKit(); }, true);
    documents.addMenuItem (ko ("SFZ 가져오기"), [this] { importSfzKit(); });
    documents.addMenuItem (ko ("내보내기"), [this] { exportKit(); });

    ui::setupLabel (*this, kitInfo, {}, ui::Text::caption);
    kitInfo.setJustificationType (juce::Justification::centredRight);

    //==============================================================================
    // 패드 목록
    padList.setRowHeight (26);
    padList.setOutlineThickness (0);
    padList.setColour (juce::ListBox::backgroundColourId, juce::Colour());    // 칸 바탕이 비치게
    ui::noFocus (padList);
    addAndMakeVisible (padList);

    ui::setupButton (*this, addPadButton, ko ("패드 추가"), [this] { addPad(); });
    ui::setButtonIcon (addPadButton, ui::Icon::plus);
    ui::setupButton (*this, removePadButton, ko ("삭제"), [this] { removePad(); });
    ui::setButtonIcon (removePadButton, ui::Icon::trash);
    removePadButton.setTooltip (ko ("고른 패드를 킷에서 지우기"));

    //==============================================================================
    // 머리줄: ● 킥 [✎ 이름 바꾸기]  치는 키 [Z][X]  ……  들어 보기 [약|중|강]
    ui::setupLabel (*this, padTitle, {}, ui::Text::title);
    padTitle.setFont (ui::font (ui::type::display, true));
    padTitle.addMouseListener (this, false);    // 두 번 누르면 이름 바꾸기
    ui::setupButton (*this, renamePadButton, ko ("이름 바꾸기"), [this] { renamePad(); });
    ui::setButtonIcon (renamePadButton, ui::Icon::edit);
    renamePadButton.setTooltip (ko ("이름 바꾸기 · 이름을 두 번 눌러도 됨"));

    ui::setupLabel (*this, previewCaption, ko ("들어 보기"), ui::Text::caption);
    previewCaption.setJustificationType (juce::Justification::centredRight);
    ui::setupButton (*this, softButton, ko ("약"), [this] { session.previewPad (selectedPad, 0.3f); });
    ui::setupButton (*this, mediumButton, ko ("중"), [this] { session.previewPad (selectedPad, 0.65f); });
    ui::setupButton (*this, hardButton, ko ("강"), [this] { session.previewPad (selectedPad, 1.0f); });
    softButton.setTooltip (ko ("약하게"));
    mediumButton.setTooltip (ko ("중간"));
    hardButton.setTooltip (ko ("세게"));

    // 믹서에서 건 뮤트·솔로 때문에 이 패드가 들리지 않으면 들어 보기 옆에 알린다.
    ui::setupLabel (*this, silencedNote, {}, ui::Text::warning);
    silencedNote.setJustificationType (juce::Justification::centredRight);
    silencedNote.setTooltip (ko ("믹서에서 풀기"));

    softButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    mediumButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    hardButton.setConnectedEdges (juce::Button::ConnectedOnLeft);

    //==============================================================================
    // 소리: [‹] [소리 이름 ▾] [›] 1 / 15. 넘기며 들어 본다. 넘긴 뒤에는 [처음 소리로].
    ui::setupLabel (*this, soundCaption, ko ("소리"), ui::Text::caption);
    soundPicker.onClick = [this] { showSoundMenu(); };
    ui::noFocus (soundPicker);
    addAndMakeVisible (soundPicker);

    // 직접 고른 샘플(번호 -1)에서는 [‹]가 마지막 소리로, [›]가 첫 소리로 간다.
    ui::setupButton (*this, previousSoundButton, {}, [this]
    {
        const auto index = session.getKitDocument().getPadSoundIndex (selectedPadId());
        chooseSound (index < 0 ? -1 : index - 1);
    });
    ui::setupButton (*this, nextSoundButton, {}, [this] { chooseSound (session.getKitDocument().getPadSoundIndex (selectedPadId()) + 1); });
    ui::setButtonIcon (previousSoundButton, ui::Icon::chevronLeft);
    ui::setButtonIcon (nextSoundButton, ui::Icon::chevronRight);
    previousSoundButton.setComponentID ("previousSound");
    nextSoundButton.setComponentID ("nextSound");
    previousSoundButton.setTooltip (ko ("앞 소리"));
    nextSoundButton.setTooltip (ko ("다음 소리"));
    ui::setupLabel (*this, soundCount, {}, ui::Text::caption);
    soundCount.setFont (ui::numberFont (ui::type::body));
    soundCount.setTooltip (ko ("모아 둔 소리 가운데 몇 번째"));

    ui::setupToggle (*this, familyButton, ko ("같은 악기 함께"), {}, true);
    ui::setToggleStyle (familyButton, ui::ToggleStyle::checkbox);
    familyButton.setTooltip (ko ("같은 악기의 패드도 함께 바꾸기 · 하이햇, 스네어 등"));

    ui::setupButton (*this, firstSoundButton, ko ("처음 소리로"), [this] { goBackToFirstSound(); });
    ui::setButtonIcon (firstSoundButton, ui::Icon::undo);
    ui::setButtonKind (firstSoundButton, ui::ButtonKind::quiet);
    firstSoundButton.setComponentID ("firstSound");
    firstSoundButton.setVisible (false);

    //==============================================================================
    // 조절 항목. 두 개씩 한 줄: 음량 · 피치 / 시작 · 세기 곡선. 팬과 리버브는 믹서에서 고친다.
    struct FieldSpec
    {
        const char* name;
        const char* caption;
        const char* tip;
        double minimum, maximum, step, defaultValue;
        const char* suffix;
        int decimals;
        double midPoint;    // 0이 아니면 슬라이더 가운데에 이 값이 오게 한다 (넓은 범위에서 자주 쓰는 쪽을 세밀하게)
    };

    // 음량은 0 ~ 10배. 1.0을 가운데에 두어, 왼쪽 절반이 0 ~ 1, 오른쪽 절반이 1 ~ 10이다.
    const FieldSpec specs[] = {
        { "volume", "음량", "0 ~ 10배", 0.0, static_cast<double> (hvd::maxPadVolume), 0.01, 1.0, "", 2, 1.0 },
        { "pitch", "피치", "반음 단위", -12.0, 12.0, 0.1, 0.0, "", 1, 0.0 },
        { "startMs", "시작", "앞부분 건너뛰기", 0.0, 200.0, 0.5, 0.0, "ms", 1, 0.0 },
        { "velocityCurve", "세기 곡선", "클수록 약한 타가 더 작게", 0.2, 2.5, 0.05, 1.0, "", 2, 0.0 },
    };

    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        auto& field = fields[i];
        const auto& spec = specs[i];

        field.name = spec.name;
        field.slider.setComponentID (spec.name);
        ui::setupLabel (*this, field.caption, ko (spec.caption), ui::Text::caption);
        ui::setupSlider (*this, field.slider, spec.minimum, spec.maximum, spec.step, spec.defaultValue, ko (spec.suffix), spec.decimals);
        field.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, valueBoxWidth, 26);
        field.caption.setTooltip (ko (spec.tip));
        field.slider.setTooltip (ko (spec.tip));

        if (spec.midPoint != 0.0)
            field.slider.setSkewFactorFromMidPoint (spec.midPoint);

        field.slider.onValueChange = [this, &field]
        {
            if (updating)
                return;

            // 소리에는 바로 반영하고, 파일에는 마우스를 놓은 뒤에 저장한다.
            session.setPadValue (selectedPad, field.name, field.slider.getValue());
            session.markKitEdited();
        };
    }

    // 값 상자에 단위를 붙인다: 음량 ×1.00, 피치 +1.5 반음
    auto& volume = fields[0].slider;
    volume.textFromValueFunction = [] (double value) { return ko ("×") + juce::String (value, 2); };
    volume.valueFromTextFunction = [] (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue(); };
    fields[1].slider.textFromValueFunction = pitchText;

    for (auto& field : fields)
        field.slider.updateText();

    //==============================================================================
    // 믹서 값 줄 (읽기만)과 [믹서에서 열기]
    ui::setupButton (*this, mixerButton, ko ("믹서에서 열기"), [this]
    {
        if (showPageNamed != nullptr)
            showPageNamed ("mixer");
    });
    ui::setButtonKind (mixerButton, ui::ButtonKind::quiet);
    mixerButton.setTooltip (ko ("팬 · 리버브 · 뮤트 · 솔로는 믹서에서"));

    //==============================================================================
    // 샘플: 머리줄(요약, [파일 보기], [펼치기]), 세기 단계 막대. 펼치면 세기 구간마다 한 줄과 바꾸기·더하기 버튼
    ui::setupLabel (*this, samplesCaption, ko ("샘플"), ui::Text::heading);
    samplesCaption.setTooltip (ko ("세기 구간마다 한 줄 · 같은 줄은 번갈아 냄"));
    ui::setupLabel (*this, samplesSummary, {}, ui::Text::caption);
    ui::setupButton (*this, filesButton, ko ("파일 보기"), [this] { revealSamples(); });
    ui::setButtonIcon (filesButton, ui::Icon::folder);
    filesButton.setTooltip (ko ("샘플 폴더 열기"));
    ui::setupButton (*this, expandButton, ko ("펼치기"), [this] { showSampleFiles (! filesShown); });
    ui::setButtonIcon (expandButton, ui::Icon::chevronDown);
    expandButton.setTooltip (ko ("파일 목록"));
    expandButton.setComponentID ("expandSamples");

    ui::setupLabel (*this, samplesText, {}, ui::Text::detail);
    samplesText.setJustificationType (juce::Justification::topLeft);
    samplesList.setViewedComponent (&samplesText, false);
    samplesList.setScrollBarsShown (true, false);
    samplesList.getVerticalScrollBar().setAutoHide (false);    // 넘길 것이 있으면 늘 보인다 (layoutEditor가 켜고 끈다)
    samplesList.setComponentID ("sampleFiles");
    ui::noFocus (samplesList);
    addChildComponent (samplesList);

    ui::setupButton (*this, replaceButton, ko ("샘플 바꾸기"), [this] { chooseSamples (false); });
    ui::setupButton (*this, appendButton, ko ("샘플 더하기"), [this] { chooseSamples (true); });
    replaceButton.setComponentID ("replaceSamples");
    appendButton.setComponentID ("appendSamples");
    replaceButton.setTooltip (ko ("이 패드의 샘플을 고른 파일로"));
    appendButton.setTooltip (ko ("고른 파일을 지금 샘플에 더하기"));

    // 버튼 종류: 드문 일은 조용하게, 지우는 일은 위험 표시
    for (auto* button : { &renamePadButton, &filesButton, &expandButton, &addPadButton })
        ui::setButtonKind (*button, ui::ButtonKind::quiet);

    ui::setButtonKind (removePadButton, ui::ButtonKind::danger);

    dropArea.onClick = [this] (bool append) { if (selectedPadId().isNotEmpty()) chooseSamples (append); };
    addAndMakeVisible (dropArea);

    // 무대 미리보기: 이름과 키는 그 패드 것만 따로 그린다.
    previewView.setShowingLabels (false);
    previewView.setSize (stageWidth, stageHeight);

    session.addChangeListener (this);
    rebuild();
}

DocumentBar::Source KitPage::makeDocumentSource()
{
    DocumentBar::Source source;
    source.noun = ko ("킷");
    source.names = [this] { return session.getKitFolderNames(); };
    source.current = [this] { return session.getKitFolderName(); };
    source.select = [this] (const juce::String& name) { return session.selectKit (name); };
    source.label = [this] (const juce::String& folder) { return readDocumentName (session.getKitsFolder().getChildFile (folder).getChildFile ("kit.json")); };
    source.copyName = [this] { return session.getKitDocument().getName() + ko (" 사본"); };
    // 샘플 파일을 함께 써서 곧 끝나지만, 링크를 못 만드는 디스크에서는 몇십 초 걸린다: 다른 스레드에서 하고 진행은 윗줄 상태 등에.
    // 다 되면 이 화면에서 원본 킷을 고른 채 기다렸을 때만 그 킷으로 바뀐다. 아니면 알림으로 (MainComponent::copiedKitStepOf).
    source.duplicate = [this] (const juce::String& name) { return session.startKitCopy (name); };
    source.displayName = [this] { return session.getKitDocument().getName(); };
    source.renameNote = ko ("목록과 상태 줄에 보일 킷 이름을 적으세요. 폴더 이름은 그대로입니다.");
    source.rename = [this] (const juce::String& name)
    {
        session.getKitDocument().setName (name);
        session.saveKit (true);
    };
    source.file = [this] { return session.getKitFile(); };
    source.restore = [this] (const juce::File& backup) { return session.restoreKitBackup (backup); };
    source.backups = &session.getBackups();
    source.replaceText = [this] (const juce::String& text)
    {
        const ui::WaitCursor wait;    // 킷을 다시 읽는다
        return session.replaceKitText (text);
    };
    source.flush = [this] { session.flushKitEdit(); };
    return source;
}

KitPage::~KitPage()
{
    session.removeChangeListener (this);
}

void KitPage::pageShown()
{
    // 킷 목록은 보일 때마다 다시 읽는다 (밖에서 더한 킷 폴더도. 이름은 파일마다 기억해 두어 빠르다).
    documents.refresh();

    if (stageStale)
        renderStage();

    showPad();
    updateShortcuts();
}

void KitPage::pageHidden()
{
    session.setControlShortcuts (false);
}

void KitPage::showSampleFiles (bool shouldShow)
{
    filesShown = shouldShow;
    expandButton.setButtonText (filesShown ? ko ("접기") : ko ("펼치기"));
    ui::setButtonIcon (expandButton, filesShown ? ui::Icon::chevronUp : ui::Icon::chevronDown);
    samplesList.setViewPosition (0, 0);
    layoutEditor();
    repaint();
}

void KitPage::updateShortcuts()
{
    // Ctrl+Z 등을 누르는 동안 Z가 드럼을 치지 않게 한다. 다만 키 배열이 Ctrl을 연주 키로 쓰면(심벌 멈춤 등)
    // Ctrl을 누른 채 친 키도 연주이므로 단축키를 받지 않는다. 되돌리기는 [↶] [↷]로 한다.
    const auto shortcuts = ! session.playsControlKeys();
    documents.setShortcutsShown (shortcuts);

    if (isVisible())
        session.setControlShortcuts (shortcuts);
}

void KitPage::shortcutPressed (const juce::KeyPress& key)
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

//==============================================================================
void KitPage::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();

    // 패드 목록과 편집 칸
    ui::fillPanel (g, listPanel);
    ui::fillPanel (g, editorPanel);

    // 목록 머리: "패드" 23
    if (! listHeader.isEmpty())
    {
        auto header = listHeader;
        g.setColour (t.text);
        g.setFont (ui::font (ui::type::heading, true));
        g.drawText (ko ("패드"), header.removeFromLeft (header.getWidth() / 2), juce::Justification::centredLeft, false);
        g.setColour (t.faint);
        g.setFont (ui::numberFont (ui::type::caption));
        g.drawText (juce::String (getNumRows()), header, juce::Justification::centredRight, false);
    }

    paintHeader (g);

    fillCard (g, soundCard);
    fillCard (g, controlsCard);
    fillCard (g, mixerCard);
    fillCard (g, samplesCard);

    // 소리 카드: 무대 미리보기와 그 설명
    if (! previewArea.isEmpty())
    {
        paintPreview (g, previewArea);

        if (! noteArea.isEmpty())
        {
            g.setColour (t.faint);
            g.setFont (ui::font (ui::type::caption));
            ui::drawTextLine (g, ko ("오른쪽은 무대에서 이 패드의 자리"), noteArea);
        }
    }

    paintMixerRow (g);
    paintLayers (g);
}

void KitPage::paintHeader (juce::Graphics& g) const
{
    if (headerArea.isEmpty())
        return;

    const auto& t = ui::theme();
    const auto id = selectedPadId();

    // 패드 색 점
    if (id.isNotEmpty())
    {
        g.setColour (ui::padColour (id));
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ static_cast<float> (headerArea.getX()) + 5.5f,
                                                                           static_cast<float> (headerArea.getCentreY()) }));
    }

    // 치는 키: "치는 키" [Z] [X] [페달 2] (자리가 모자라면 뒤를 "+n"으로)
    if (keysArea.isEmpty() || padKeys.isEmpty())
        return;

    auto area = keysArea;
    const auto captionFont = ui::font (ui::type::caption);
    const auto caption = ko ("치는 키");
    g.setColour (t.muted);
    g.setFont (captionFont);
    g.drawText (caption, area.removeFromLeft (ui::textWidth (captionFont, caption) + 6), juce::Justification::centredLeft, false);

    auto x = area.getX();
    const auto right = area.getRight();

    for (int i = 0; i < padKeys.size(); ++i)
    {
        const auto rest = padKeys.size() - i;
        const auto width = keyChipWidth (padKeys[i]);
        const auto moreWidth = rest > 1 ? keyChipWidth ("+" + juce::String (rest - 1)) + 4 : 0;

        if (x + width + moreWidth > right)
        {
            drawKeyChip (g, "+" + juce::String (rest), x, area.getCentreY(), t.field, t.lineStrong, t.muted);
            break;
        }

        x += drawKeyChip (g, padKeys[i], x, area.getCentreY(), t.field, t.lineStrong, t.text) + 4;
    }
}

void KitPage::paintPreview (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto& t = ui::theme();
    const auto box = area.toFloat();

    juce::Path clip;
    clip.addRoundedRectangle (box, t.radius.chip);

    // 고른 패드가 그림의 어디에 있는지: 그림에 따로 없는 패드(하이햇 스플래시 등)는 대신 보이는 패드의 자리
    auto target = juce::isPositiveAndBelow (selectedPad, static_cast<int> (shownAs.size())) ? shownAs[static_cast<std::size_t> (selectedPad)] : selectedPad;
    juce::Rectangle<float> spot;

    for (const auto& hit : previewView.getHitAreas())
    {
        const auto& item = previewView.getItems()[static_cast<std::size_t> (hit.index)];

        if (item.pad == target && ! item.fixed)
        {
            spot = hit.bounds;
            break;
        }
    }

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (clip);
        g.setColour (t.well);
        g.fillRect (box);

        if (spot.isEmpty() || ! previewStage.isValid())
        {
            g.setColour (t.faint);
            g.setFont (ui::font (ui::type::caption));
            g.drawText (ko ("그림에 없음"), box, juce::Justification::centred, false);
        }
        else
        {
            // 패드 둘레를 미리보기 칸의 비율로 잘라 온다 (패드가 칸의 절반쯤).
            const auto side = juce::jmax (spot.getWidth(), spot.getHeight()) * 2.1f;
            auto crop = juce::Rectangle<float> (side * box.getWidth() / box.getHeight(), side).withCentre (spot.getCentre());
            const auto stageBounds = juce::Rectangle<float> (static_cast<float> (stageWidth), static_cast<float> (stageHeight));

            if (crop.getWidth() > stageBounds.getWidth() || crop.getHeight() > stageBounds.getHeight())
                crop = crop.withSizeKeepingCentre (juce::jmin (crop.getWidth(), stageBounds.getWidth()), juce::jmin (crop.getHeight(), stageBounds.getHeight()));

            crop = crop.constrainedWithin (stageBounds);

            const auto scale = box.getWidth() / crop.getWidth();
            const auto toBox = juce::AffineTransform::translation (-crop.getX(), -crop.getY()).scaled (scale, box.getHeight() / crop.getHeight())
                                                     .translated (box.getX(), box.getY());
            g.drawImageTransformed (previewStage, juce::AffineTransform::scale (static_cast<float> (stageWidth) / static_cast<float> (previewStage.getWidth()))
                                                     .followedBy (toBox));

            // 스포트: 고른 패드 밖은 어둡게, 둘레에 어두운 테와 흰 고리
            const auto ring = spot.expanded (spot.getWidth() * 0.06f, spot.getHeight() * 0.06f).transformedBy (toBox);
            juce::Path outside;
            outside.addRectangle (box);
            outside.addEllipse (ring);
            outside.setUsingNonZeroWinding (false);
            g.setColour (t.shadow.withAlpha (0.5f));    // 그림자 색: 밝은 테마에서도 어둡게 덮는다
            g.fillPath (outside);

            g.setColour (t.background);
            g.drawEllipse (ring, 5.0f);
            g.setColour (t.on);
            g.drawEllipse (ring, 2.0f);

            // 그 패드를 치는 키 (무대의 키 캡 색)
            if (! padKeys.isEmpty())
            {
                // 칸에 들어가는 만큼만 (넷까지)
                auto widths = 0, shown = 0;

                for (int i = 0; i < juce::jmin (4, padKeys.size()); ++i)
                {
                    const auto next = widths + keyChipWidth (padKeys[i]) + (i > 0 ? 4 : 0);

                    if (next > juce::roundToInt (box.getWidth()) - 12)
                        break;

                    widths = next;
                    ++shown;
                }

                auto x = juce::roundToInt (box.getCentreX()) - widths / 2;
                const auto y = juce::roundToInt (box.getBottom()) - 18;

                for (int i = 0; i < shown; ++i)
                    x += drawKeyChip (g, padKeys[i], x, y, t.stage.keycap, t.stage.keycapEdge, t.stage.keycapText) + 4;
            }
        }
    }

    g.setColour (t.line);
    g.drawRoundedRectangle (box.reduced (0.5f), t.radius.chip, 1.0f);
}

void KitPage::paintMixerRow (juce::Graphics& g) const
{
    if (mixerCard.isEmpty() || selectedPadId().isEmpty())
        return;

    const auto& t = ui::theme();
    auto row = mixerCard.reduced (ui::space::large, 0).withTrimmedRight (mixerButton.getWidth());

    const auto bold = ui::font (ui::type::body, true);
    g.setColour (t.text);
    g.setFont (bold);
    g.drawText (ko ("믹서"), row.removeFromLeft (ui::textWidth (bold, ko ("믹서")) + 2), juce::Justification::centredLeft, false);

    row.removeFromLeft (ui::space::small);
    g.setColour (t.lineStrong);
    g.fillRect (row.removeFromLeft (1).withSizeKeepingCentre (1, 14));
    row.removeFromLeft (ui::space::small);

    // 팬 가운데 · 리버브 12% · 뮤트 끔 · 솔로 끔. 켜진 뮤트 · 솔로는 주의 색.
    const auto muted = session.isPadMuted (selectedPad);
    const auto solo = session.isPadSolo (selectedPad);

    struct Part { juce::String text; bool warn; };
    const Part parts[] = {
        { ko ("팬 ") + panWords (session.getPadValue (selectedPad, "pan")), false },
        { ko ("리버브 ") + ui::formatPercent (session.getPadValue (selectedPad, "reverbSend") * 100.0), false },
        { muted ? ko ("뮤트 켬") : ko ("뮤트 끔"), muted },
        { solo ? ko ("솔로 켬") : ko ("솔로 끔"), solo },
    };

    const auto f = ui::font (ui::type::body);
    const auto dot = ui::separator();
    g.setFont (f);

    for (std::size_t i = 0; i < std::size (parts); ++i)
    {
        if (i > 0)
        {
            g.setColour (t.faint);
            g.drawText (dot, row.removeFromLeft (ui::textWidth (f, dot)), juce::Justification::centred, false);
        }

        const auto width = juce::jmin (row.getWidth(), ui::textWidth (f, parts[i].text) + 2);
        g.setColour (parts[i].warn ? t.warning : t.muted);
        g.drawText (parts[i].text, row.removeFromLeft (width), juce::Justification::centredLeft, true);

        if (row.getWidth() <= 0)
            break;
    }
}

void KitPage::paintLayers (juce::Graphics& g) const
{
    if (layersArea.isEmpty() || layerCounts.empty())
        return;

    const auto& t = ui::theme();
    auto area = layersArea;
    const auto captionFont = ui::font (ui::type::caption);
    const auto soft = ko ("여리게"), loud = ko ("세게");

    g.setFont (captionFont);
    g.setColour (t.muted);
    area.removeFromBottom (16);    // 아래 줄은 단계마다의 "n단 · n개"
    const auto softWidth = ui::textWidth (captionFont, soft) + 12;
    const auto loudWidth = ui::textWidth (captionFont, loud) + 12;
    g.drawText (soft, area.removeFromLeft (softWidth).withTrimmedBottom (2), juce::Justification::bottomLeft, false);
    g.drawText (loud, area.removeFromRight (loudWidth).withTrimmedBottom (2), juce::Justification::bottomRight, false);

    // 세기 단계마다 한 덩어리: 샘플 수만큼 칸 (6칸까지), 센 단계일수록 높다. 아래에 "n단 · n개".
    const auto count = static_cast<int> (layerCounts.size());
    const auto gap = count > 8 ? 6 : 14;
    const auto blockWidth = juce::jmin (112, (area.getWidth() - gap * (count - 1)) / juce::jmax (1, count));

    if (blockWidth < 10)
        return;

    auto x = area.getX();
    const auto bottom = area.getBottom();
    const auto small = ui::font (ui::type::small);

    for (int i = 0; i < count; ++i)
    {
        const auto files = layerCounts[static_cast<std::size_t> (i)];
        const auto cells = juce::jlimit (1, 6, files);
        const auto height = 8 + juce::roundToInt (16.0f * static_cast<float> (i) / static_cast<float> (juce::jmax (1, count - 1)));
        const auto cellWidth = (static_cast<float> (blockWidth) - 3.0f * static_cast<float> (cells - 1)) / static_cast<float> (cells);

        for (int c = 0; c < cells; ++c)
        {
            g.setColour (c == 0 ? t.faint : t.lineStrong);
            g.fillRoundedRectangle (static_cast<float> (x) + static_cast<float> (c) * (cellWidth + 3.0f), static_cast<float> (bottom - height),
                                    juce::jmax (2.0f, cellWidth), static_cast<float> (height), 2.0f);
        }

        if (blockWidth >= 48)
        {
            g.setColour (t.faint);
            g.setFont (small);
            g.drawText (juce::String (i + 1) + ko ("단 · ") + juce::String (files) + ko ("개"),
                        juce::Rectangle<int> (x, bottom + 2, blockWidth + gap, 14), juce::Justification::centredLeft, true);
        }

        x += blockWidth + gap;
    }
}

KitPage::DropArea::DropArea()
{
    ui::noFocus (*this);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip (ko ("눌러서 파일 고르기 · Ctrl을 누르고 누르면 더하기"));
}

void KitPage::DropArea::mouseUp (const juce::MouseEvent& event)
{
    if (event.mouseWasClicked() && isEnabled() && onClick != nullptr)
        onClick (event.mods.isCtrlDown());
}

void KitPage::DropArea::paint (juce::Graphics& g)
{
    const auto dropZone = getLocalBounds();
    const auto& t = ui::theme();
    const auto zone = dropZone.toFloat().reduced (0.75f);
    juce::Path outline, dashed;
    outline.addRoundedRectangle (zone, t.radius.card);
    const float dashes[] = { 5.0f, 4.0f };
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
    g.setColour (t.lineStrong);
    g.fillPath (dashed);

    // 가운데: ⤓ 소리 파일을 여기나 목록의 패드 위에 끌어 놓아도 바뀝니다  Ctrl 더하기
    const auto text = ko ("소리 파일을 여기나 목록의 패드 위에 끌어 놓아도 바뀝니다");
    const auto tail = ko ("Ctrl 더하기");
    const auto f = ui::font (ui::type::body);
    const auto small = ui::font (ui::type::caption);
    auto textWidth = ui::textWidth (f, text);
    auto tailWidth = ui::textWidth (small, tail);
    const auto room = dropZone.getWidth() - 48;
    auto shownText = text;

    if (17 + 10 + textWidth + 10 + tailWidth > room)
    {
        shownText = ko ("소리 파일을 끌어 놓아도 바뀝니다");
        textWidth = ui::textWidth (f, shownText);
    }

    if (17 + 10 + textWidth + 10 + tailWidth > room)
        tailWidth = 0;

    const auto total = 17 + 10 + textWidth + (tailWidth > 0 ? 10 + tailWidth : 0);
    auto row = dropZone.withSizeKeepingCentre (juce::jmin (total, room), 20);

    ui::icons::draw (g, ui::Icon::importIn, row.removeFromLeft (17).toFloat(), t.muted);
    row.removeFromLeft (10);
    g.setColour (t.muted);
    g.setFont (f);
    ui::drawTextLine (g, shownText, row.removeFromLeft (juce::jmin (row.getWidth(), textWidth + 2)));

    if (tailWidth > 0)
    {
        row.removeFromLeft (8);
        g.setColour (t.faint);
        g.setFont (small);
        g.drawText (tail, row, juce::Justification::centredLeft, false);
    }
}

void KitPage::paintOverChildren (juce::Graphics& g)
{
    // 소리 파일을 끌고 들어오면 편집 칸에 점선 테두리와 놓는 법을 띄운다.
    if (! fileDragOver || editorPanel.isEmpty())
        return;

    const auto& t = ui::theme();
    const auto area = editorPanel.toFloat();

    g.setColour (t.panel.withAlpha (0.92f));
    g.fillRoundedRectangle (area, t.radius.panel);

    juce::Path outline, dashed;
    outline.addRoundedRectangle (area.reduced (6.0f), t.radius.panel);
    const float dashes[] = { 8.0f, 6.0f };
    juce::PathStrokeType (2.0f).createDashedStroke (dashed, outline, dashes, 2);
    g.setColour (t.on);
    g.fillPath (dashed);

    g.setColour (t.text);
    g.setFont (ui::font (ui::type::section, true));
    g.drawText (padTitle.getText() + ui::separator() + (dropAppends ? ko ("놓으면 더하기") : ko ("놓으면 바꾸기") + ui::separator() + ko ("Ctrl 더하기")),
                editorPanel, juce::Justification::centred, true);
}

//==============================================================================
void KitPage::resized()
{
    auto area = getLocalBounds();

    // 윗줄: [킷 목록] [복제] [백업] [⋯] [↶] [↷]  ……  샘플 수 · 크기 · 라이선스
    auto top = area.removeFromTop (ui::space::control);
    documents.setBounds (top.removeFromLeft (juce::jmin (documents.getIdealWidth(), top.getWidth())));
    top.removeFromLeft (ui::space::large);
    kitInfo.setBounds (top);
    kitInfo.setVisible (top.getWidth() >= 160);    // 모자라면 목록의 툴팁으로만 본다
    area.removeFromTop (ui::space::medium);

    // 왼쪽: 패드 목록 (머리 "패드 23", 맨 아래 [+ 패드 추가])
    const auto listWidth = juce::jlimit (220, 300, juce::roundToInt (area.getWidth() * 0.21));
    listPanel = area.removeFromLeft (listWidth);
    auto list = listPanel.reduced (ui::space::small, ui::space::medium);
    listHeader = list.removeFromTop (28).reduced (ui::space::small, 0);
    list.removeFromTop (ui::space::tight);
    auto addRow = list.removeFromBottom (ui::space::control);
    addPadButton.setBounds (addRow.removeFromLeft (juce::jmin (addRow.getWidth(), ui::idealButtonWidth (addPadButton))));
    list.removeFromBottom (ui::space::small);
    padList.setBounds (list);
    fitPadRows();

    // 다 안 들어가면 줄의 배수로 잘라 반쯤 잘린 줄이 보이지 않게 한다 (넘기면 된다).
    if (const auto rowHeight = padList.getRowHeight(); rowHeight > 0 && getNumRows() * rowHeight > list.getHeight())
        padList.setBounds (list.withHeight (list.getHeight() / rowHeight * rowHeight));

    area.removeFromLeft (ui::space::large);
    editorPanel = area;
    editorArea = area.reduced (ui::space::xlarge, juce::jmin (18, juce::jmax (ui::space::large, area.getHeight() / 40)));

    layoutEditor();
}

void KitPage::fitPadRows()
{
    // 패드가 많으면 줄을 조금 낮춰(28 → 24) 되도록 스크롤 없이 다 보이게 한다.
    padList.setRowHeight (juce::jlimit (24, 28, padList.getHeight() / juce::jmax (1, getNumRows())));
}

void KitPage::layoutEditor()
{
    auto editor = editorArea;

    //==============================================================================
    // 머리줄: ● 킥 [✎ 이름 바꾸기]  치는 키 [Z] [X]  ……  (뮤트 알림) 들어 보기 [약|중|강]
    headerArea = editor.removeFromTop (headerHeight);
    auto title = headerArea;

    constexpr int listenWidth = 44;
    hardButton.setBounds (title.removeFromRight (listenWidth).withSizeKeepingCentre (listenWidth, ui::space::control));
    mediumButton.setBounds (title.removeFromRight (listenWidth).withSizeKeepingCentre (listenWidth, ui::space::control));
    softButton.setBounds (title.removeFromRight (listenWidth).withSizeKeepingCentre (listenWidth, ui::space::control));
    title.removeFromRight (ui::space::small);

    const auto captionWidth = ui::textWidth (previewCaption);
    previewCaption.setVisible (title.getWidth() > 420);

    if (previewCaption.isVisible())
        previewCaption.setBounds (title.removeFromRight (captionWidth));

    title.removeFromRight (ui::space::large);

    if (silencedNote.getText().isNotEmpty())
    {
        silencedNote.setBounds (title.removeFromRight (ui::textWidth (silencedNote)));
        title.removeFromRight (ui::space::large);
    }

    title.removeFromLeft (11 + ui::space::medium);    // 패드 색 점
    padTitle.setBounds (title.removeFromLeft (juce::jmin (juce::jmax (60, title.getWidth() - 140), ui::textWidth (padTitle) + 4)));
    title.removeFromLeft (ui::space::small);

    // 이름 바꾸기: 자리가 넉넉하면 글자와 아이콘, 모자라면 아이콘만
    const auto renameText = ko ("이름 바꾸기");
    const auto wideRename = title.getWidth() >= 300;
    renamePadButton.setButtonText (wideRename ? renameText : juce::String());
    renamePadButton.setBounds (title.removeFromLeft (wideRename ? ui::idealButtonWidth (renamePadButton) : ui::space::control)
                                   .withSizeKeepingCentre (wideRename ? ui::idealButtonWidth (renamePadButton) : ui::space::control, 28));
    title.removeFromLeft (ui::space::xlarge);
    keysArea = title.getWidth() >= 100 ? title : juce::Rectangle<int>();

    editor.removeFromTop (14);

    //==============================================================================
    // 카드 높이: 다 들어가면 보통, 아니면 소리·조절 카드를 줄인다. 샘플 카드는 남는 자리에 세기 단계 막대를 그린다.
    // 파일 목록을 펼치면 목록이 먼저다: 다 안 들어가면 카드를 줄이고, 그래도 세 줄이 안 들어가면 믹서 값 줄(읽기만)을 숨긴다.
    // 그보다 긴 목록은 칸 안에서 넘긴다.
    const auto listShown = hasSamples && filesShown;
    const auto lineHeight = samplesText.getFont().getHeight();
    const auto listLines = juce::jmax (1, juce::StringArray::fromLines (samplesText.getText()).size());
    const auto listHeight = juce::roundToInt (std::ceil (static_cast<float> (listLines) * lineHeight)) + 6;    // Label의 위아래 테 포함
    const auto samplesWanted = listShown ? samplesRow + listHeight + ui::space::medium : samplesRow;
    const auto samplesMinimum = juce::jmin (samplesWanted, samplesRow + juce::roundToInt (3.0f * lineHeight) + 6 + ui::space::medium);

    const auto rest = editor.getHeight();
    auto fixedGaps = 4 * cardGap + dropHeight + mixerHeight;
    compact = rest < soundFull + controlsFull + samplesWanted + fixedGaps;
    const auto soundHeight = compact ? soundCompact : soundFull;
    const auto controlsHeight = compact ? controlsCompact : controlsFull;

    mixerShown = ! (listShown && rest - soundHeight - controlsHeight - fixedGaps < samplesMinimum);

    if (! mixerShown)
        fixedGaps -= mixerHeight + cardGap;

    const auto samplesRoom = juce::jmax (samplesRow, rest - soundHeight - controlsHeight - fixedGaps);
    showLayers = hasSamples && ! filesShown && samplesRoom >= samplesWithLayers && ! layerCounts.empty();
    const auto samplesHeight = listShown ? juce::jmin (samplesRoom, samplesWanted) : (showLayers ? samplesWithLayers : samplesRow);

    //==============================================================================
    // 소리 카드: "소리" / [‹] [소리 이름 ▾] [›] 1 / 15 / ☑ 같은 악기 함께 [처음 소리로] / 설명 줄. 오른쪽에 무대 미리보기.
    soundCard = editor.removeFromTop (soundHeight);
    editor.removeFromTop (cardGap);
    auto sound = soundCard.reduced (ui::space::large, 0);

    const auto previewHeight = soundHeight - 20;
    const auto previewWidth = juce::roundToInt (previewHeight * 0.85f);
    const auto previewFits = sound.getWidth() >= 2 * arrowWidth + 220 + 60 + previewWidth + 14;
    previewArea = previewFits ? sound.removeFromRight (previewWidth).withSizeKeepingCentre (previewWidth, previewHeight) : juce::Rectangle<int>();

    if (previewFits)
        sound.removeFromRight (14);

    soundCaption.setBounds (sound.getX(), soundCard.getY() + 10, 80, 20);
    auto pickRow = juce::Rectangle<int> (sound.getX(), soundCard.getY() + 36, sound.getWidth(), ui::size::large);
    previousSoundButton.setBounds (pickRow.removeFromLeft (arrowWidth));
    pickRow.removeFromLeft (6);
    soundCount.setBounds (pickRow.removeFromRight (56));
    pickRow.removeFromRight (ui::space::small);
    nextSoundButton.setBounds (pickRow.removeFromRight (arrowWidth));
    pickRow.removeFromRight (6);
    soundPicker.setBounds (pickRow);

    auto familyRow = juce::Rectangle<int> (sound.getX(), soundCard.getY() + 36 + ui::size::large + 12, sound.getWidth(), 28);
    familyButton.setBounds (familyRow.removeFromLeft (juce::jmin (familyRow.getWidth(), ui::idealButtonWidth (familyButton) + 4)));
    familyRow.removeFromLeft (ui::space::large);
    firstSoundButton.setBounds (familyRow.removeFromLeft (juce::jmin (familyRow.getWidth(), ui::idealButtonWidth (firstSoundButton))));

    noteArea = ! compact && previewFits ? juce::Rectangle<int> (sound.getX(), familyRow.getBottom() + 12, sound.getWidth(), 18) : juce::Rectangle<int>();

    //==============================================================================
    // 조절 카드: 두 개씩 한 줄. 보통은 이름 줄 아래에 슬라이더, 줄이면 이름과 슬라이더가 한 줄.
    controlsCard = editor.removeFromTop (controlsHeight);
    editor.removeFromTop (cardGap);
    auto controls = controlsCard.reduced (ui::space::large, 14);

    for (std::size_t i = 0; i < fields.size(); i += 2)
    {
        auto row = controls.removeFromTop (compact ? ui::space::control : captionHeight + 4 + ui::space::control);
        controls.removeFromTop (compact ? ui::space::medium : ui::space::large);

        auto leftHalf = row.removeFromLeft ((row.getWidth() - 2 * ui::space::xlarge) / 2);
        auto rightHalf = row.withTrimmedLeft (2 * ui::space::xlarge);

        for (auto [half, field] : { std::pair { leftHalf, &fields[i] }, std::pair { rightHalf, &fields[i + 1] } })
        {
            if (compact)
            {
                field->caption.setBounds (half.removeFromLeft (76));
            }
            else
            {
                field->caption.setBounds (half.removeFromTop (captionHeight));
                half.removeFromTop (4);
            }

            field->slider.setBounds (half);
        }
    }

    //==============================================================================
    // 믹서 값 줄: 믹서 | 팬 가운데 · 리버브 100% · 뮤트 끔 · 솔로 끔   [믹서에서 열기]
    mixerCard = mixerShown ? editor.removeFromTop (mixerHeight) : juce::Rectangle<int>();

    if (mixerShown)
        editor.removeFromTop (cardGap);

    mixerButton.setVisible (mixerShown);
    mixerButton.setBounds (mixerCard.reduced (ui::space::small, 0).removeFromRight (ui::idealButtonWidth (mixerButton))
                               .withSizeKeepingCentre (ui::idealButtonWidth (mixerButton), 28));

    //==============================================================================
    // 샘플 카드. 머리줄: 샘플 요약 …… [샘플 바꾸기] [샘플 더하기] [파일 보기] [펼치기]
    // 바꾸기·더하기는 샘플이 없거나 목록을 펼쳤을 때 머리줄에 둔다 (높이와 상관없이 늘 보이게).
    samplesCard = editor.removeFromTop (samplesHeight);
    editor.removeFromTop (cardGap);
    auto samples = samplesCard.reduced (ui::space::large, 0);
    auto samplesHead = samples.removeFromTop (samplesRow).withSizeKeepingCentre (samples.getWidth(), ui::space::control);

    samplesCaption.setBounds (samplesHead.removeFromLeft (ui::textWidth (samplesCaption) + 2));
    samplesHead.removeFromLeft (ui::space::small);

    const auto sampleButtons = listShown || ! hasSamples;
    filesButton.setVisible (hasSamples);
    expandButton.setVisible (hasSamples);
    samplesList.setVisible (listShown);
    replaceButton.setVisible (sampleButtons);
    appendButton.setVisible (sampleButtons);

    if (hasSamples)
    {
        expandButton.setBounds (samplesHead.removeFromRight (ui::idealButtonWidth (expandButton)));
        samplesHead.removeFromRight (ui::space::tight);

        // 펼쳐서 버튼이 넷이면 [파일 보기]는 자리가 모자랄 때 아이콘만
        const auto buttonsWidth = sampleButtons ? ui::idealButtonWidth (replaceButton) + ui::space::tight + ui::idealButtonWidth (appendButton) + ui::space::small : 0;
        filesButton.setButtonText (ko ("파일 보기"));
        const auto filesWide = samplesHead.getWidth() - buttonsWidth - ui::idealButtonWidth (filesButton) >= 120;

        if (! filesWide)
            filesButton.setButtonText ({});

        filesButton.setBounds (samplesHead.removeFromRight (filesWide ? ui::idealButtonWidth (filesButton) : ui::space::control));
        samplesHead.removeFromRight (ui::space::small);
    }

    if (sampleButtons)
    {
        appendButton.setBounds (samplesHead.removeFromRight (ui::idealButtonWidth (appendButton)));
        samplesHead.removeFromRight (ui::space::tight);
        replaceButton.setBounds (samplesHead.removeFromRight (ui::idealButtonWidth (replaceButton)));
        samplesHead.removeFromRight (ui::space::small);
    }

    // 요약("세기 6단 · 파일 18개")은 소리 칸의 둘째 줄에 이미 있으면 되풀이하지 않는다. 샘플이 없으면("없음") 늘 보인다.
    const auto pickerShowsSummary = hasSamples && soundPicker.isVisible() && soundPicker.showsDetail();
    samplesSummary.setBounds (samplesHead);
    samplesSummary.setVisible (samplesHead.getWidth() >= 48 && ! pickerShowsSummary);

    layersArea = showLayers ? samples.withTrimmedBottom (14).withTrimmedTop (-6) : juce::Rectangle<int>();

    if (listShown)
    {
        // 목록: 칸보다 길면 세로로 넘긴다. 그때는 되도록 줄의 배수로 잘라 반쯤 잘린 줄이 보이지 않게 한다.
        // 다만 JUCE 스크롤 막대는 56px쯤보다 짧으면 손잡이를 그리지 않으므로 그보다 줄이지 않는다.
        auto listArea = samples.withTrimmedBottom (ui::space::medium);
        const auto scrolls = listHeight > listArea.getHeight();

        if (scrolls)
        {
            const auto rows = juce::jmax (1, static_cast<int> (static_cast<float> (listArea.getHeight() - 4) / lineHeight));
            const auto trimmed = 3 + juce::roundToInt (static_cast<float> (rows) * lineHeight);

            if (trimmed >= 32 + 2 * samplesList.getScrollBarThickness() + 4)
                listArea.setHeight (trimmed);
        }

        samplesList.setScrollBarsShown (scrolls, false);
        samplesList.setBounds (listArea);
        samplesText.setBounds (0, 0, listArea.getWidth() - (scrolls ? samplesList.getScrollBarThickness() + ui::space::tight : 0),
                               juce::jmax (listHeight, listArea.getHeight()));
    }

    //==============================================================================
    // 끌어 놓는 자리와 [삭제] (오른쪽 끝)
    auto dropRow = editor.removeFromTop (dropHeight);
    const auto removeWidth = ui::idealButtonWidth (removePadButton);
    removePadButton.setBounds (dropRow.removeFromRight (removeWidth).withSizeKeepingCentre (removeWidth, ui::space::control));
    dropRow.removeFromRight (ui::space::medium);
    dropArea.setBounds (dropRow);
}

//==============================================================================
int KitPage::getNumRows()
{
    const auto* kit = session.getKit();
    return kit != nullptr ? static_cast<int> (kit->pads.size()) : 0;
}

void KitPage::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto* kit = session.getKit();

    if (kit == nullptr || ! juce::isPositiveAndBelow (row, static_cast<int> (kit->pads.size())))
        return;

    const auto& pad = kit->pads[static_cast<std::size_t> (row)];
    const auto id = juce::String (pad.id);
    const auto empty = session.getKitDocument().countSamples (id) == 0;
    const auto& t = ui::theme();

    // 악기 묶음이 바뀌는 줄 위에 가는 선
    if (row > 0 && groupOf (juce::String (kit->pads[static_cast<std::size_t> (row - 1)].id)) != groupOf (id))
    {
        g.setColour (t.line);
        g.fillRect (12, 0, width - 24, 1);
    }

    const auto rowArea = juce::Rectangle<int> (width, height).reduced (0, 2).withTrimmedTop (1).toFloat();

    // 고른 줄: 회색 바탕과 왼쪽 흰 막대
    if (selected)
    {
        g.setColour (t.select);
        g.fillRoundedRectangle (rowArea, t.radius.control);
        g.setColour (t.on);
        g.fillRoundedRectangle (rowArea.withWidth (3.0f).reduced (0.0f, 4.0f), 1.5f);
    }

    const auto quietRow = pad.layers.empty();
    const auto centreY = rowArea.getCentreY();
    g.setColour (quietRow ? t.disabledText : ui::padColour (id));
    g.fillEllipse (16.0f, centreY - 4.0f, 8.0f, 8.0f);

    // 샘플이 없는 패드에만 오른쪽에 "없음"을 붙인다.
    const auto nameWidth = width - 34 - (empty ? 52 : 12);
    g.setColour (quietRow ? t.disabledText : (selected ? t.text : t.quiet));
    g.setFont (ui::font (ui::type::body, selected));
    g.drawText (fromUtf8 (pad.name), juce::Rectangle<int> (34, 0, nameWidth, height).withY (juce::roundToInt (rowArea.getY())).withHeight (juce::roundToInt (rowArea.getHeight())),
                juce::Justification::centredLeft, true);

    if (empty)
    {
        g.setColour (t.warning);
        g.setFont (ui::font (ui::type::caption));
        g.drawText (ko ("없음"), width - 52, 0, 40, height, juce::Justification::centredRight, true);
    }
}

void KitPage::selectedRowsChanged (int lastRowSelected)
{
    if (updating || lastRowSelected < 0)
        return;

    selectedPad = lastRowSelected;
    showPad();
}

void KitPage::listBoxItemClicked (int row, const juce::MouseEvent& event)
{
    // 목록에서 패드를 더블 클릭하지 않아도, 고르면서 소리를 들어 볼 수 있게 한다.
    if (event.mods.isLeftButtonDown())
        session.previewPad (row, 0.8f);
}

void KitPage::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (event.eventComponent == &padTitle)
        renamePad();
}

juce::String KitPage::selectedPadId() const
{
    return session.getPadId (selectedPad);
}

//==============================================================================
void KitPage::rebuild()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    shownDocuments = session.getDocumentsSerial();
    shownKitList = session.getKitListSerial();

    documents.refresh();

    const auto& stats = session.getKitStats();
    const auto& document = session.getKitDocument();
    // 킷의 이름은 창 아래의 상태 줄에 나오므로 여기에는 적지 않는다.
    juce::String info;
    info << ko ("샘플 ") << stats.numSamples << ko ("개")
         << ui::separator() << juce::roundToInt (static_cast<double> (stats.memoryBytes) / 1.0e6) << "MB";

    if (const auto license = document.getProperty ("license").toString(); license.isNotEmpty())
        info << ui::separator() << license;

    kitInfo.setText (info, juce::dontSendNotification);
    documents.setInfo (info);

    padList.updateContent();
    fitPadRows();
    selectedPad = juce::jlimit (0, juce::jmax (0, getNumRows() - 1), selectedPad);
    padList.selectRow (selectedPad, true, true);
    padList.repaint();

    // 넘겨 보던 킷이 아니면 [처음 소리로]를 잊는다.
    if (browse.has_value() && browse->kitFolder != session.getKitFolderName())
        browse.reset();

    // 무대 그림은 보일 때만 다시 그린다 (키 화면에서 키 하나 고칠 때마다 숨은 이 화면이 그리지 않게).
    if (isVisible())
        renderStage();
    else
        stageStale = true;

    showPad();
    updateShortcuts();    // 키 배열이 바뀌면 Ctrl이 연주 키인지도 바뀐다
}

void KitPage::renderStage()
{
    stageStale = false;
    shownAs.clear();
    const auto* kit = session.getKit();

    if (kit == nullptr)
    {
        previewView.setItems ({});
        previewStage = {};
        return;
    }

    const auto mapping = session.getMapping();
    auto built = kitlayout::buildItems (*kit, mapping.get(), session.getKitDocument());
    shownAs = std::move (built.shownAs);
    previewView.setItems (std::move (built.items));

    // 잘라서 키워 보이므로 1.5배로 한 번 그려 둔다 (흐려지지 않게). 킷이나 키 배열이 바뀔 때만 다시 그린다.
    constexpr float stageScale = 1.5f;
    previewStage = juce::Image (juce::Image::ARGB, juce::roundToInt (stageWidth * stageScale), juce::roundToInt (stageHeight * stageScale), true);
    previewView.renderTo (previewStage, stageScale);
}

void KitPage::showPad()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);

    const auto id = selectedPadId();
    const auto hasPad = id.isNotEmpty();
    const auto* kit = session.getKit();
    const auto& document = session.getKitDocument();

    // 다른 패드를 고르면 [처음 소리로]를 잊는다.
    if (browse.has_value() && browse->pad != id)
        browse.reset();

    // 제목은 이름만. 내부 id는 툴팁으로 본다.
    padTitle.setText (hasPad && kit != nullptr ? fromUtf8 (kit->pads[static_cast<std::size_t> (selectedPad)].name) : ko ("패드 없음"),
                      juce::dontSendNotification);
    padTitle.setTooltip (hasPad ? id : juce::String());

    // 치는 키
    padKeys.clear();

    if (const auto mapping = session.getMapping(); mapping != nullptr && hasPad
                                                     && juce::isPositiveAndBelow (selectedPad, static_cast<int> (mapping->keysForPad.size())))
        for (const auto key : mapping->keysForPad[static_cast<std::size_t> (selectedPad)])
            padKeys.addIfNotAlreadyThere (fromUtf8 (hvd::keyLabel (key)));

    // 뮤트했거나 다른 패드를 솔로로 둔 패드는 들어 봐도 조용하다.
    auto anySolo = false;

    for (int pad = 0; pad < getNumRows(); ++pad)
        anySolo = anySolo || session.isPadSolo (pad);

    silencedNote.setText (! hasPad ? juce::String()
                                   : session.isPadMuted (selectedPad) ? ko ("믹서에서 뮤트")
                                   : anySolo && ! session.isPadSolo (selectedPad) ? ko ("다른 패드 솔로") : juce::String(),
                          juce::dontSendNotification);

    for (auto& field : fields)
    {
        field.slider.setEnabled (hasPad);

        if (hasPad)
            field.slider.setValue (session.getPadValue (selectedPad, field.name), juce::dontSendNotification);
    }

    // 모아 둔 소리
    const auto sounds = document.getPadSounds (id);
    const auto soundIndex = document.getPadSoundIndex (id);

    soundPicker.title = sounds.isEmpty() ? ko ("모아 둔 소리 없음")
                      : soundIndex >= 0 ? (sounds.getReference (soundIndex).name.isNotEmpty() ? sounds.getReference (soundIndex).name : sounds.getReference (soundIndex).id)
                                        : ko ("직접 고른 샘플");
    soundPicker.setEnabled (! sounds.isEmpty());
    soundPicker.setTooltip (sounds.isEmpty() ? juce::String() : ko ("모아 둔 소리 목록"));
    previousSoundButton.setEnabled (sounds.size() > 1);
    nextSoundButton.setEnabled (sounds.size() > 1);
    familyButton.setEnabled (! sounds.isEmpty());

    soundCount.setText (sounds.isEmpty() ? juce::String()
                                         : (soundIndex >= 0 ? juce::String (soundIndex + 1) : ui::dash()) + " / " + juce::String (sounds.size()),
                        juce::dontSendNotification);

    // [처음 소리로]: 넘겨 본 뒤 처음 소리와 다를 때만
    const auto browsed = browse.has_value() && soundPicker.title != browse->firstName;
    firstSoundButton.setVisible (browsed);

    if (browse.has_value())
        firstSoundButton.setTooltip (ko ("넘기기 전 소리: ") + browse->firstName);

    // 샘플: 요약 한 줄 ("세기 6단 · 파일 18개"), 세기 단계마다 샘플 수, 펼치면 세기 구간마다 한 줄.
    juce::StringArray lines;

    for (const auto& line : document.describeSamples (id))
        lines.add (line.length() > 150 ? line.substring (0, 150) + " …" : line);

    const auto files = document.countSamples (id);
    hasSamples = files > 0;

    layerCounts.clear();

    if (const auto* layers = document.findPad (id)["layers"].getArray())
        for (const auto& layer : *layers)
            layerCounts.push_back (layer["samples"].isArray() ? layer["samples"].getArray()->size() : 0);
    else if (hasSamples)
        layerCounts.push_back (files);

    juce::String summary;

    if (! hasSamples)
        summary = ko ("없음");
    else if (lines.size() > 1)
        summary << ko ("세기 ") << lines.size() << ko ("단") << ui::separator() << ko ("파일 ") << files << ko ("개");
    else
        summary << ko ("파일 ") << files << ko ("개");

    soundPicker.detail = hasSamples ? summary : juce::String();
    soundPicker.repaint();

    samplesSummary.setText (summary, juce::dontSendNotification);
    samplesSummary.setColour (juce::Label::textColourId, hasSamples ? ui::theme().muted : ui::theme().warning);
    samplesText.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);

    for (auto* button : { &renamePadButton, &softButton, &mediumButton, &hardButton, &replaceButton, &appendButton, &removePadButton, &mixerButton })
        button->setEnabled (hasPad);

    dropArea.setEnabled (hasPad);

    layoutEditor();
    repaint();
}

//==============================================================================
bool KitPage::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
        if (ui::isAudioFile (juce::File (path)))
            return true;

    return false;
}

void KitPage::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    fileDragOver = true;
    fileDragMove (files, x, y);
    repaint();
}

void KitPage::fileDragMove (const juce::StringArray&, int x, int y)
{
    // 탐색기에서 끄는 동안에는 이 창이 키 메시지를 받지 않아 currentModifiers가 낡았다. 키 상태를 바로 읽는다.
    // 놓을 때도 이 함수가 먼저 불리므로(filesDropped는 나중에 온다) 놓은 순간의 Ctrl이 남는다.
    const auto appends = juce::ModifierKeys::getCurrentModifiersRealtime().isCtrlDown();

    // 패드 목록의 한 줄 위에 있으면 그 패드를 고른다. 놓으면 그 패드에 들어간다.
    if (const auto row = padList.getRowContainingPosition (x - padList.getX(), y - padList.getY());
        padList.getBounds().contains (x, y) && row >= 0 && row != selectedPad)
    {
        padList.selectRow (row);
        repaint();
    }

    if (appends != dropAppends)
    {
        dropAppends = appends;
        repaint();
    }
}

void KitPage::fileDragExit (const juce::StringArray&)
{
    fileDragOver = false;
    repaint();
}

void KitPage::filesDropped (const juce::StringArray& files, int, int)
{
    fileDragOver = false;
    repaint();

    juce::Array<juce::File> audioFiles;

    for (const auto& path : files)
        if (const juce::File file (path); ui::isAudioFile (file))
            audioFiles.add (file);

    applySamples (audioFiles, dropAppends);
}

void KitPage::chooseSamples (bool append)
{
    const juce::File startFolder (session.getSetting ("sampleFolder", session.getKitFile().getParentDirectory().getFullPathName()).toString());

    ui::chooseFiles (chooser, append ? ko ("더할 샘플 고르기") : ko ("바꿀 샘플 고르기"), startFolder, ui::audioFilePatterns(),
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::canSelectMultipleItems,
                    [this, append] (const juce::Array<juce::File>& files)
                    {
                        session.setSetting ("sampleFolder", files.getFirst().getParentDirectory().getFullPathName());
                        applySamples (files, append);
                    });
}

void KitPage::applySamples (const juce::Array<juce::File>& files, bool append)
{
    const auto id = selectedPadId();

    if (id.isEmpty() || files.isEmpty())
        return;

    if (! append)
        session.keepKitBackup();    // 교체는 패드의 레이어를 통째로 바꾼다

    if (const auto error = session.getKitDocument().setPadSamples (id, files, append); error.isNotEmpty())
    {
        ui::showMessage (ko ("샘플을 바꾸지 못했습니다"), error, ui::NoticeKind::warning);
        return;
    }

    session.saveKit (true);
    session.previewPad (selectedPad, 0.9f);
}

void KitPage::revealSamples()
{
    // 첫 샘플 파일을 탐색기에서 보인다. 경로는 킷 폴더 기준이다.
    const auto pad = session.getKitDocument().findPad (selectedPadId());
    juce::var first;

    if (const auto* layers = pad["layers"].getArray(); layers != nullptr && ! layers->isEmpty())
        first = (*layers)[0]["samples"][0];
    else
        first = pad["samples"][0];

    const auto folder = session.getKitFile().getParentDirectory();
    const auto file = first.toString().isNotEmpty() ? folder.getChildFile (first.toString()) : folder;
    (file.exists() ? file : folder).revealToUser();
}

void KitPage::showSoundMenu()
{
    const auto id = selectedPadId();
    const auto& document = session.getKitDocument();
    const auto sounds = document.getPadSounds (id);
    const auto current = document.getPadSoundIndex (id);

    if (sounds.isEmpty())
        return;

    juce::PopupMenu menu;

    for (int i = 0; i < sounds.size(); ++i)
        menu.addItem (i + 1, sounds.getReference (i).name.isNotEmpty() ? sounds.getReference (i).name : sounds.getReference (i).id, true, i == current);

    juce::Component::SafePointer<KitPage> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&soundPicker).withMinimumWidth (soundPicker.getWidth()),
                        [safe, id] (int result)
                        {
                            if (safe != nullptr && result > 0 && safe->selectedPadId() == id)
                                safe->chooseSound (result - 1);
                        });
}

void KitPage::chooseSound (int index)
{
    const auto id = selectedPadId();
    auto& document = session.getKitDocument();
    const auto count = document.getPadSounds (id).size();

    if (id.isEmpty() || count == 0)
        return;

    // 끝을 넘으면 처음으로 돌아간다.
    index = ((index % count) + count) % count;

    // 처음 넘길 때의 모습을 남긴다 (모든 패드의 소리 항목: 같은 악기로 함께 바뀌는 패드까지).
    if (! browse.has_value() || browse->pad != id)
    {
        SoundBrowse started;
        started.kitFolder = session.getKitFolderName();
        started.pad = id;
        started.firstName = soundPicker.title;

        for (const auto& padId : document.getPadIds())
        {
            const auto pad = document.findPad (padId);
            started.saved.push_back ({ padId, pad["sound"].clone(), pad["layers"].clone(), pad["samples"].clone() });
        }

        browse = std::move (started);
    }

    if (document.selectPadSound (id, index, familyButton.getToggleState()) > 0)
    {
        const ui::WaitCursor wait;    // 처음 고른 소리는 샘플을 디코드한다
        session.saveKit (true);
        session.previewPad (selectedPad, 0.9f);
    }
}

void KitPage::goBackToFirstSound()
{
    if (! browse.has_value() || browse->kitFolder != session.getKitFolderName())
        return;

    // 소리 항목만 넘기기 전으로 돌린다. 음량 등 그 사이 고친 다른 값은 그대로 둔다.
    auto& document = session.getKitDocument();

    for (const auto& saved : browse->saved)
    {
        document.setPadProperty (saved.pad, "sound", saved.sound);
        document.setPadProperty (saved.pad, "layers", saved.layers);
        document.setPadProperty (saved.pad, "samples", saved.samples);
    }

    browse.reset();

    {
        const ui::WaitCursor wait;
        session.saveKit (true);
    }

    session.previewPad (selectedPad, 0.9f);
}

void KitPage::renamePad()
{
    const auto id = selectedPadId();
    const auto* kit = session.getKit();

    if (id.isEmpty() || kit == nullptr)
        return;

    ui::promptForText (this, ko ("패드 이름 바꾸기"), ko ("화면에 보여 줄 이름을 적으세요."),
                       fromUtf8 (kit->pads[static_cast<std::size_t> (selectedPad)].name),
                       [this, id] (juce::String name)
                       {
                           if (name.trim().isEmpty())
                               return;

                           session.getKitDocument().setPadName (id, name.trim());
                           session.saveKit (true);
                       },
                       ko ("바꾸기"));
}

void KitPage::addPad()
{
    ui::promptForText (this, ko ("패드 추가"), ko ("새 패드의 이름을 적으세요. 샘플과 키는 만든 뒤에 정합니다."),
                       ko ("새 패드"),
                       [this] (juce::String name)
                       {
                           if (session.getKitDocument().addPad (name.trim().isEmpty() ? ko ("새 패드") : name.trim()).isEmpty())
                               return;

                           selectedPad = getNumRows();    // 새 패드는 맨 뒤에 생긴다
                           session.saveKit (true);
                       },
                       ko ("추가"));
}

void KitPage::removePad()
{
    const auto id = selectedPadId();

    if (id.isEmpty())
        return;

    // 키 배열은 다른 킷과 함께 쓰는 파일이라 그 패드를 치는 키는 지우지 않는다. 몇 개인지만 알린다.
    const auto& keymap = session.getKeymapDocument();
    juce::StringArray keys;

    for (int i = 0; i < keymap.getNumBindings(); ++i)
    {
        const auto line = keymap.getBinding (i);
        const auto mentions = [&id] (const juce::var& swaps)
        {
            if (const auto* object = swaps.getDynamicObject())
                for (const auto& pair : object->getProperties())
                    if (pair.name.toString() == id || pair.value.toString() == id)
                        return true;

            return false;
        };

        if (keymap.getBindingPads (i).contains (id) || line["releasePad"] == id || line["splash"] == id
            || mentions (line["swap"]) || mentions (line["releasedSwap"]))
            keys.addIfNotAlreadyThere (line["key"].toString());
    }

    auto message = padTitle.getText() + ko (" 패드를 킷에서 지웁니다. 샘플 파일은 남습니다.");

    if (! keys.isEmpty())
        message << "\n" << ko ("키 ") << keys.size() << ko ("개가 이 패드를 칩니다. 그 키는 키 배열에 남지만 소리가 나지 않습니다.");

    ui::confirm (this, ko ("패드 삭제"), message, ko ("삭제"),
                 [this, id]
                 {
                     session.keepKitBackup();
                     session.getKitDocument().removePad (id);
                     session.saveKit (true);
                 },
                 true);
}

void KitPage::importKit()
{
    ui::chooseFiles (chooser, ko ("가져올 킷(ZIP) 고르기"), juce::File(), "*.zip",
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [this] (const juce::Array<juce::File>& files)
                    {
                        juce::String error;

                        {
                            const ui::WaitCursor wait;    // 압축을 풀고 킷을 읽는다
                            error = session.importKit (files.getFirst());
                        }

                        if (error.isNotEmpty())
                            ui::showMessage (ko ("킷을 가져오지 못했습니다"), error, ui::NoticeKind::warning);
                    });
}

void KitPage::importSfzKit()
{
    const juce::File startFolder (session.getSetting ("sfzFolder", juce::String()).toString());
    ui::chooseFiles (chooser, ko ("가져올 SFZ 파일 고르기"), startFolder, "*.sfz",
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [this] (const juce::Array<juce::File>& files)
                    {
                        const auto file = files.getFirst();
                        session.setSetting ("sfzFolder", file.getParentDirectory().getFullPathName());
                        const auto result = importSfz (file, session.getKitsFolder());

                        if (result.error.isNotEmpty())
                        {
                            ui::showMessage (ko ("SFZ를 가져오지 못했습니다"), result.error, ui::NoticeKind::warning);
                            return;
                        }

                        if (const auto error = session.selectKit (result.kitFolderName); error.isNotEmpty())
                        {
                            ui::showMessage (ko ("킷을 읽지 못했습니다"), error, ui::NoticeKind::warning);
                            return;
                        }

                        juce::String summary;
                        summary << ko ("패드 ") << result.numPads << ko ("개, 샘플 ") << result.numSamples << ko ("개를 가져왔습니다.");

                        if (result.numMissing > 0)
                            summary << "\n" << ko ("찾지 못한 샘플 파일: ") << result.numMissing << ko ("개");

                        summary << "\n\n" << ko ("샘플은 원래 자리의 파일을 씁니다. 그 폴더를 옮기면 소리가 나지 않습니다.")
                                << "\n" << ko ("표준 드럼 번호가 아닌 패드는 키 배열 화면에서 키를 정하세요.");
                        ui::showMessage (ko ("SFZ를 가져왔습니다"), summary, ui::NoticeKind::done);
                    });
}

void KitPage::exportKit()
{
    const auto suggested = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                               .getChildFile (session.getKitFolderName() + ".zip");

    ui::chooseFiles (chooser, ko ("킷을 ZIP으로 내보내기"), suggested, "*.zip",
                    juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
                    [this] (const juce::Array<juce::File>& files)
                    {
                        const auto file = files.getFirst();
                        juce::String error;

                        {
                            const ui::WaitCursor wait;    // 샘플까지 묶어 몇 초에서 몇십 초 걸린다
                            error = session.exportKit (file.withFileExtension ("zip"));
                        }

                        if (error.isNotEmpty())
                            ui::showMessage (ko ("킷을 내보내지 못했습니다"), error, ui::NoticeKind::warning);
                        else
                            ui::notify (ko ("킷을 내보냈습니다"), ui::NoticeKind::done, ko ("폴더 열기"),
                                        [zip = file.withFileExtension ("zip")] { zip.revealToUser(); });
                    });
}
