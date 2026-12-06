#include "PlayPage.h"

#include "KitLayout.h"
#include "ScoreControls.h"
#include "Shortcuts.h"
#include "StatusJobs.h"
#include "core/PadKinds.h"

namespace
{

/** 키 옆에 붙여 보여 줄 타격 방식 이름. 단타는 붙이지 않는다. */
juce::String strokeTag (const hvd::Stroke& stroke)
{
    switch (stroke.type)
    {
        case hvd::Stroke::Type::single:     return {};
        case hvd::Stroke::Type::downUp:     return ko ("(뗌)");
        case hvd::Stroke::Type::multi:      return stroke.firstScale >= 1.0f ? ko ("(더블)")
                                                 : stroke.numExtra >= 2 ? ko ("(드래그)") : ko ("(플램)");
        case hvd::Stroke::Type::repeat:     return ko ("(반복)");
        case hvd::Stroke::Type::buzz:       return ko ("(버즈)");
        case hvd::Stroke::Type::pattern:    return ko ("(패턴)");
    }

    return {};
}

constexpr int standGap = 16;      // 보면대 아래 끝과 드럼 그림 사이
constexpr int stripGap = 8;       // 드럼 그림과 반주 줄 사이

// 상태 줄 보기 도구의 사이
constexpr int toolGap = 6;        // 보기 전환 · 이름 · 키 · 배치 편집 사이
constexpr int silenceGap = ui::space::large;    // 왼쪽 묶음과 [소리 끄기] 사이 (최소)

juce::String editTip()       { return ko ("악기를 끌어 옮기고 휠로 크기를 바꿈"); }

int captionWidth()           { return ui::textWidth (ui::font (ui::type::caption), ko ("보기")) + 8; }

} // namespace

//==============================================================================
PlayPage::StatusTools::StatusTools (PlayPage& owner)
    : page (owner)
{
    ui::noFocus (*this);

    // 보기 전환: [타일 | 드럼 세트]
    ui::setupSegmented (*this, viewButtons, juce::StringArray (ko ("타일"), ko ("드럼 세트")), 1, [this] (int view) { page.setShowingSet (view == 1); });
    ui::setButtonIcon (viewButtons[0], ui::Icon::grid);
    ui::setButtonIcon (viewButtons[1], ui::Icon::drum);

    // 그림 위에 이름과 키를 적을지
    labelsChip.setButtonText (ko ("이름 · 키"));
    labelsChip.setToggleState (static_cast<bool> (page.session.getSetting ("kitLabels", true)), juce::dontSendNotification);
    labelsChip.onClick = [this]
    {
        page.kitView.setShowingLabels (labelsChip.getToggleState());
        page.session.setSetting ("kitLabels", labelsChip.getToggleState());
    };
    addAndMakeVisible (labelsChip);

    ui::setupButton (*this, editButton, ko ("배치 편집"), [this] { page.setEditing (true); });
    ui::setButtonKind (editButton, ui::ButtonKind::quiet);
    ui::setButtonIcon (editButton, ui::Icon::move);

    // 소리 끄기는 Esc와 같다: 울리는 소리만 멈추고, 자동연주 · 받아 적기가 미리 넘겨 둔 음표와 박은 둔다.
    ui::setupButton (*this, silenceButton, ko ("소리 끄기"), [this] { shortcuts::perform (shortcuts::Action::soundOff, page.session); });
    ui::setButtonKind (silenceButton, ui::ButtonKind::quiet);
    ui::setButtonIcon (silenceButton, ui::Icon::mute);

    // 아이콘만 남아도 이름으로 찾을 수 있게 (화면 찍기 도구의 --state, 화면 읽기 프로그램)
    for (auto* button : std::initializer_list<juce::Button*> { &viewButtons[0], &viewButtons[1], &labelsChip, &editButton, &silenceButton })
    {
        button->setName (button->getButtonText());
        button->setTitle (button->getButtonText());
    }

    // 배치 편집 막대. 기본 배치로는 사용자가 맞춘 배치를 지우므로 위험 버튼으로 두고 확인을 받는다.
    ui::setupButton (*this, resetButton, ko ("기본 배치로"), [this] { page.confirmResetLayout(); });
    ui::setupButton (*this, doneButton, ko ("완료"), [this] { page.setEditing (false); });
    ui::setButtonKind (resetButton, ui::ButtonKind::danger);
    ui::setButtonKind (doneButton, ui::ButtonKind::primary);
    doneButton.setTooltip (shortcuts::withKey (ko ("배치 편집 완료"), "Esc"));

    for (auto* button : std::initializer_list<juce::Component*> { &viewButtons[0], &viewButtons[1], &labelsChip, &editButton, &silenceButton, &resetButton, &doneButton })
        ui::setCompact (*button, true);

    applyForm (0);
    setSize (getIdealWidth(), ui::size::compact);
    update();
}

void PlayPage::StatusTools::update()
{
    editing = page.kitView.isEditing();

    // [소리 끄기]의 툴팁에 단축키를 적는다 (Esc를 드럼 키로 쓰는 키 배열이면 키가 없다).
    if (const auto tip = shortcuts::tooltip (ko ("울리는 소리를 모두 멈춤"), shortcuts::Action::soundOff, page.session.getMapping().get()); tip != silenceTip)
    {
        silenceTip = tip;
        applyForm (form);
    }

    viewButtons[0].setToggleState (! page.showingSet, juce::dontSendNotification);
    viewButtons[1].setToggleState (page.showingSet, juce::dontSendNotification);

    // 보이는 것만 왼쪽부터 채운다: 타일 보기에서는 이름 · 키와 배치 편집이 없다.
    for (auto* component : std::initializer_list<juce::Component*> { &viewButtons[0], &viewButtons[1], &silenceButton })
        component->setVisible (! editing);

    labelsChip.setVisible (page.showingSet && ! editing);
    editButton.setVisible (page.showingSet && ! editing);
    resetButton.setVisible (editing);
    doneButton.setVisible (editing);

    // 가장 작은 폭이 바뀌면 (보기 전환, 배치 편집) 상태 줄이 글과 이 도구를 다시 놓는다.
    const auto minimum = getMinimumWidth();

    if (static_cast<int> (getProperties().getWithDefault ("minWidth", -1)) != minimum)
    {
        getProperties().set ("minWidth", minimum);

        if (auto* parent = getParentComponent())
            parent->resized();
    }

    resized();
    repaint();
}

void PlayPage::StatusTools::applyForm (int level)
{
    form = juce::jlimit (0, lastForm, level);

    // 글을 뺀 부품은 이름을 툴팁에 적는다.
    const auto set = [] (juce::Button& button, bool withText, const juce::String& tip)
    {
        const auto text = withText ? button.getName() : juce::String();

        if (button.getButtonText() != text)
            button.setButtonText (text);

        button.setTooltip (tip);
    };

    set (viewButtons[0], form < 2, form < 2 ? juce::String() : viewButtons[0].getName());
    set (viewButtons[1], form < 2, form < 2 ? juce::String() : viewButtons[1].getName());
    set (editButton, form < 3, form < 3 ? editTip() : editButton.getName() + ui::separator() + editTip());
    set (silenceButton, form < 3, form < 3 ? silenceTip : silenceButton.getName() + ui::separator() + silenceTip);
    set (labelsChip, form < 4, form < 4 ? juce::String() : labelsChip.getName());
}

int PlayPage::StatusTools::formWidth (int level)
{
    applyForm (level);

    if (editing)
        return ui::idealButtonWidth (resetButton) + toolGap + ui::idealButtonWidth (doneButton) + 8;

    return (form < 1 ? captionWidth() : 0) + ui::idealButtonWidth (viewButtons[0]) + ui::idealButtonWidth (viewButtons[1])
         + (labelsChip.isVisible() ? toolGap + labelsChip.getIdealWidth() : 0)
         + (editButton.isVisible() ? toolGap + ui::idealButtonWidth (editButton) : 0)
         + silenceGap + ui::idealButtonWidth (silenceButton);
}

int PlayPage::StatusTools::getIdealWidth()
{
    const auto shown = form;
    const auto width = formWidth (0);
    applyForm (shown);
    return width;
}

int PlayPage::StatusTools::getMinimumWidth()
{
    const auto shown = form;
    const auto width = formWidth (lastForm);
    applyForm (shown);
    return width;
}

void PlayPage::StatusTools::resized()
{
    auto area = getLocalBounds();
    const auto place = [&area] (juce::Component& component, int width, bool fromRight = false)
    {
        width = juce::jmin (width, area.getWidth());
        component.setBounds (fromRight ? area.removeFromRight (width) : area.removeFromLeft (width));
    };

    captionArea = editTitleArea = {};

    if (editing)
    {
        // 편집 막대: 왼쪽에 이름과 할 수 있는 것, 오른쪽 끝에 [기본 배치로] [완료]
        place (doneButton, ui::idealButtonWidth (doneButton) + 8, true);
        area.removeFromRight (toolGap);
        place (resetButton, ui::idealButtonWidth (resetButton), true);
        area.removeFromRight (ui::space::large);
        editTitleArea = area;
        return;
    }

    // 받은 폭에 들어가는 가장 자세한 모양을 고른다 ('보기' 글 → 보기 전환 아이콘만 → 배치 편집 · 소리 끄기 아이콘만 → 이름 · 키 스위치만).
    auto level = 0;

    while (level < lastForm && formWidth (level) > getWidth())
        ++level;

    applyForm (level);

    // 오른쪽 끝: [소리 끄기]
    place (silenceButton, ui::idealButtonWidth (silenceButton), true);
    area.removeFromRight (silenceGap);

    // 왼쪽: '보기' [타일 | 드럼 세트] [이름 · 키] [배치 편집]
    if (form < 1)
        captionArea = area.removeFromLeft (captionWidth());

    for (auto& button : viewButtons)
        place (button, ui::idealButtonWidth (button));

    if (labelsChip.isVisible())
    {
        area.removeFromLeft (toolGap);
        place (labelsChip, labelsChip.getIdealWidth());
    }

    if (editButton.isVisible())
    {
        area.removeFromLeft (toolGap);
        place (editButton, ui::idealButtonWidth (editButton));
    }
}

void PlayPage::StatusTools::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    g.setFont (ui::font (ui::type::caption));

    if (! captionArea.isEmpty())
    {
        g.setColour (t.faint);
        g.drawText (ko ("보기"), captionArea, juce::Justification::centredLeft, false);
    }

    if (! editTitleArea.isEmpty())
    {
        // 배치 편집 중: 이름(불빛, 그림의 테두리와 같은 색)과 할 수 있는 것
        auto area = editTitleArea;
        const auto titleFont = ui::font (ui::type::caption, true);
        const auto titleText = ko ("배치 편집");
        g.setColour (t.flame);
        g.setFont (titleFont);
        g.drawText (titleText, area.removeFromLeft (ui::textWidth (titleFont, titleText) + 10), juce::Justification::centredLeft, false);
        g.setColour (t.muted);
        g.setFont (ui::font (ui::type::caption));
        ui::drawTextLine (g, ko ("끌기 이동 · 휠 크기"), area);
    }
}

//==============================================================================
PlayPage::PlayPage (Session& sessionToUse)
    : session (sessionToUse)
{
    // 클릭은 보통 입력 스레드가 받아 이미 쳤다 (Session::handleMouse). 화면 쪽은 그것과 맞춰 보기만 한다.
    padGrid.onPadClicked = [this] (int pad) { mouse.handleClick (tilesView, pad, false); };
    padGrid.onPadChoked = [this] (int pad) { mouse.handleClick (tilesView, pad, true); };
    kitView.onPadClicked = [this] (int index) { mouse.handleClick (setView, index, false); };
    kitView.onPadChoked = [this] (int index) { mouse.handleClick (setView, index, true); };
    addChildComponent (padGrid);
    addChildComponent (kitView);

    // 드럼 그림은 악기 묶음에 맞춰 남는 자리를 채우고, 바닥의 가장자리는 창 바탕으로 녹인다.
    kitView.setEdgeFade (true);
    kitView.setShowingLabels (static_cast<bool> (session.getSetting ("kitLabels", true)));

    // 배치를 고치면 킷 문서에 적어 두고, 마우스를 놓은 뒤에 한 번만 저장한다.
    kitView.onItemChanged = [this] (int index)
    {
        const auto& item = kitView.getItems()[static_cast<std::size_t> (index)];
        kitlayout::write (session.getKitDocument(), item.id, item.fixed ? kitlayout::fixedViewKey : kitlayout::viewKey,
                          { item.x, item.y, item.size });
        session.markKitEdited();
    };

    // 위 보면대: 악보 줄이 나타나거나 사라지면 드럼 그림의 자리가 바뀐다.
    stand.onRowsChanged = [this] { resized(); };

    // 보면대는 불투명이라 둥근 모서리 바깥에 비칠 것(창 바탕과 떠 있음 그림자)을 대신 칠해 준다.
    stand.paintBehind = [this] (juce::Graphics& g)
    {
        g.fillAll (ui::theme().background);

        if (standShadow.isValid())
            g.drawImageAt (standShadow, standShadowArea.getX() - stand.getX(), standShadowArea.getY() - stand.getY());
    };
    addAndMakeVisible (stand);
    addAndMakeVisible (trackStrip);

    session.addChangeListener (this);
    setShowingSet (session.getSetting ("padView", "set").toString() != "tiles");
    rebuild();
}

PlayPage::~PlayPage()
{
    session.setMouseTargets (nullptr);
    session.removeChangeListener (this);
}

void PlayPage::setShowingSet (bool shouldShowSet)
{
    showingSet = shouldShowSet;
    session.setSetting ("padView", showingSet ? "set" : "tiles");

    if (! showingSet)
        setEditing (false);

    padGrid.setVisible (! showingSet);
    kitView.setVisible (showingSet);
    statusTools.update();
}

void PlayPage::setEditing (bool shouldEdit)
{
    shouldEdit = shouldEdit && showingSet;

    if (shouldEdit == kitView.isEditing())
        return;

    // 배치 편집 중에는 악보 줄을 접고, 드럼 그림은 맞추지 않고 그림 전체를 자리의 0 ~ 1로 쓴다 (KitView::setFitToItems).
    kitView.setEditing (shouldEdit);
    stand.setFolded (shouldEdit);
    statusTools.update();
    resized();
}

void PlayPage::resized()
{
    auto area = getLocalBounds();

    // 아래: 반주 줄
    trackStrip.setBounds (area.removeFromBottom (juce::jmin (ui::size::transport, area.getHeight() / 5)));
    area.removeFromBottom (stripGap);

    // 위: 보면대. 악보 폭(줄 사이 8px의 네 마디)에 맞춰 가운데 둔다. 악보 줄은 드럼 자리가 절반 아래로 줄지 않을 만큼만
    // 줄 사이를 줄인다 (최소 6px). 넓은 창에서도 키우지 않는다.
    const auto pageWidth = getWidth();
    const auto standWidth = juce::jmin (area.getWidth(), ScoreStand::maxWidth);
    auto space = 0.0f;

    if (stand.areRowsShown())
    {
        const auto region = area.getHeight();
        const auto collapsed = ScoreStand::heightFor (pageWidth, 0.0f);
        const auto rowsRoom = region / 2 - collapsed - standGap - 8;    // 8: 악보 줄 위아래 틈
        const auto byHeight = static_cast<float> (rowsRoom) / (2.0f * 13.4f);
        const auto byWidth = static_cast<float> (ScoreView::rowHeightFor (standWidth - 2 * ScoreStand::rowsInset, 4)) / 13.4f;
        space = juce::jlimit (ScoreStand::minSpace, ScoreStand::wantedSpace, juce::jmin (byHeight, byWidth));
    }

    stand.setRowSpace (space > 0.0f ? space : ScoreStand::wantedSpace);
    const auto standHeight = ScoreStand::heightFor (pageWidth, space);
    stand.setBounds (area.removeFromTop (standHeight).withSizeKeepingCentre (standWidth, standHeight));
    area.removeFromTop (standGap);

    // 드럼: 악보 줄이 있으면 보면대 바로 아래부터, 접혔으면 머리줄과 가장 높은 악기 사이를 collapsedGap만큼 띄운다.
    // 타일도 같다: 접힌 머리줄의 버튼([받아 적기 ▾], [악보])과 맨 윗줄 타일 사이를 48px 넘게 둔다 (위로 빗나가 눌리지 않게).
    const auto top = stand.areRowsShown() || kitView.isEditing() ? 2 : collapsedGap - standGap;
    kitView.setFitToItems (true, { top, 8, 6, 8 });
    padGrid.setBounds (area.withTrimmedTop (stand.areRowsShown() ? 0 : collapsedGap - standGap));
    kitView.setBounds (area);

    updateShadow();
}

void PlayPage::updateShadow()
{
    // 보면대의 떠 있음 그림자는 크기가 바뀔 때만 다시 그린다 (반주 줄 · 타일이 다시 그려질 때마다 흐림을 셈하지 않게).
    const auto& shadow = ui::theme().elevation.floating;
    const auto reach = shadow.radius + juce::jmax (std::abs (shadow.offset.x), std::abs (shadow.offset.y)) + 2;
    const auto area = stand.getBounds().expanded (reach);

    if (area == standShadowArea && standShadow.isValid())
        return;

    standShadowArea = area;
    standShadow = juce::Image (juce::Image::ARGB, juce::jmax (1, area.getWidth()), juce::jmax (1, area.getHeight()), true);
    {
        juce::Graphics g (standShadow);
        juce::Path shape;
        shape.addRoundedRectangle (stand.getBounds().translated (-area.getX(), -area.getY()).toFloat(), ui::theme().radius.panel);
        shadow.drawForPath (g, shape);
    }

    // 보면대 아래로는 드럼 그림 위 끝까지 옅어져 사라진다 (그림의 녹인 가장자리에 그림자가 잘린 선으로 남지 않게).
    const auto fadeTop = stand.getBottom() - area.getY();
    const juce::Image::BitmapData pixels (standShadow, juce::Image::BitmapData::readWrite);

    for (int y = juce::jmax (0, fadeTop); y < standShadow.getHeight(); ++y)
    {
        const auto keep = juce::jlimit (0.0f, 1.0f, 1.0f - static_cast<float> (y - fadeTop) / static_cast<float> (standGap));

        for (int x = 0; x < standShadow.getWidth(); ++x)
            pixels.setPixelColour (x, y, pixels.getPixelColour (x, y).withMultipliedAlpha (keep));
    }

    repaint();
}

void PlayPage::paint (juce::Graphics& g)
{
    if (standShadow.isValid())
        g.drawImageAt (standShadow, standShadowArea.getX(), standShadowArea.getY());
}

bool PlayPage::escapePressed()
{
    // Esc: 배치 편집 중이면 마친다. 아니면 넘겨 MainComponent가 소리를 끈다 (Esc가 드럼 키이면 여기까지 오지 않는다).
    if (kitView.isEditing())
    {
        setEditing (false);
        return true;
    }

    return false;
}

bool PlayPage::canStopJob (statusjobs::Job job) const
{
    // 보면대 머리줄의 [마치기] · [자동연주]가 보이고 눌릴 때만 (배치 편집 중에는 [자동연주]가 꺼진다)
    switch (job)
    {
        case statusjobs::Job::scoreRecording:   return stand.canFinishRecording();
        case statusjobs::Job::autoplay:         return stand.canStopAutoplay();
        default:                                return false;
    }
}

void PlayPage::shortcutPressed (const juce::KeyPress& key)
{
    // Enter: 자동연주를 켜고 끈다 (악보 화면과 같다). Enter가 드럼 키이면 MainComponent가 넘기지 않는다.
    if (key == juce::KeyPress::returnKey)
    {
        stand.togglePlay();
        return;
    }

    // 악보 줄이 보일 때 좌우 방향키로 한 마디씩, PageUp / PageDown으로 구간 하나씩 옮긴다.
    if (stand.areRowsShown() && (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey))
        session.stepScoreBar (key == juce::KeyPress::rightKey ? 1 : -1);
    else if (stand.areRowsShown() && (key == juce::KeyPress::pageUpKey || key == juce::KeyPress::pageDownKey))
        session.stepScoreSection (key == juce::KeyPress::pageDownKey ? 1 : -1);
}

void PlayPage::rebuild()
{
    shownDocuments = session.getDocumentsSerial();
    const auto* kit = session.getKit();
    const auto mapping = session.getMapping();

    std::vector<PadGrid::Tile> tiles;
    std::vector<KitView::Item> items;

    shownAs.clear();
    chokeSets.clear();

    if (kit != nullptr)
    {
        // 오른쪽 단추로 잡으면 함께 멈출 패드: 같은 악기의 패드와 같은 초크 그룹의 패드 (하이햇은 모두)
        chokeSets = hvd::chokeSetsOf (*kit);

        for (std::size_t i = 0; i < kit->pads.size(); ++i)
        {
            const auto& pad = kit->pads[i];

            PadGrid::Tile tile;
            tile.name = fromUtf8 (pad.name);
            tile.colour = ui::padColour (fromUtf8 (pad.id));
            tile.hasSound = ! pad.layers.empty();

            if (mapping != nullptr && i < mapping->keysForPad.size())
            {
                for (const auto key : mapping->keysForPad[i])
                {
                    auto label = fromUtf8 (hvd::keyLabel (key));

                    // 이 키가 이 패드를 단타가 아닌 방식으로 치면 방식 이름을 붙인다.
                    for (const auto& action : mapping->onPress[key])
                    {
                        if (action.type == hvd::KeyAction::Type::hit && action.pad == i)
                        {
                            label << strokeTag (action.stroke);
                            break;
                        }
                    }

                    tile.keys.add (label);
                }
            }

            tiles.push_back (std::move (tile));
        }

        // 그림의 자리 (영상 만들기도 같은 것을 쓴다)
        auto built = kitlayout::buildItems (*kit, mapping.get(), session.getKitDocument());
        items = std::move (built.items);
        shownAs = std::move (built.shownAs);
    }

    padGrid.setTiles (std::move (tiles));
    kitView.setItems (std::move (items));

    // 지금까지의 타격 횟수를 본 것으로 쳐서, 다시 읽은 직후에 패드가 켜지지 않게 한다.
    seenHitCounts.assign (kit != nullptr ? kit->pads.size() : 0, 0);
    seenChokeCounts.assign (seenHitCounts.size(), 0);

    for (std::size_t i = 0; i < seenHitCounts.size(); ++i)
    {
        seenHitCounts[i] = session.getEngine().getHitCount (static_cast<int> (i));
        seenChokeCounts[i] = session.getEngine().getChokeCount (static_cast<int> (i));
    }

    statusTools.update();    // 키 배열이 바뀌면 [소리 끄기]의 단축키도 바뀔 수 있다
    publishMouseTargets();
}

void PlayPage::playClick (const MouseRouter::Click& click)
{
    auto pad = click.spot;
    auto followPedals = true;

    if (click.view == setView)
    {
        if (! juce::isPositiveAndBelow (click.spot, static_cast<int> (kitView.getItems().size())))
            return;

        // 그림의 두 번째 자리(닫힘 고정)는 페달을 따르지 않는다.
        const auto& item = kitView.getItems()[static_cast<std::size_t> (click.spot)];
        pad = item.pad;
        followPedals = ! item.fixed;
    }

    if (click.right)
    {
        if (juce::isPositiveAndBelow (pad, static_cast<int> (chokeSets.size())))
            session.chokePads (chokeSets[static_cast<std::size_t> (pad)]);

        return;
    }

    // 이 타격은 원래 자리 대신 두 번째 자리를 번쩍인다.
    if (! followPedals)
        session.noteMouseSpot (pad, click.spot);

    session.previewPad (pad, 0.9f, hvd::HitSource::mouse, followPedals);
}

void PlayPage::publishMouseTargets()
{
    // 이 화면이 보이고 배치를 고치는 중이 아닐 때만 입력 스레드가 클릭을 받는다.
    // 자리는 드럼 그림(또는 타일) 안에만 있다: 위의 보면대와 아래의 반주 줄 · 상태 줄은 겹치지 않는다.
    const juce::Component& shown = kitView.isVisible() ? static_cast<const juce::Component&> (kitView) : padGrid;
    auto targets = kitView.isEditing() ? nullptr : mouse.begin (shown);

    if (targets != nullptr)
    {
        const auto chokesOf = [this] (int pad)
        {
            return juce::isPositiveAndBelow (pad, static_cast<int> (chokeSets.size())) ? chokeSets[static_cast<std::size_t> (pad)]
                                                                                      : std::vector<std::uint16_t>();
        };

        if (kitView.isVisible())
        {
            for (const auto& area : kitView.getHitAreas())
            {
                const auto& item = kitView.getItems()[static_cast<std::size_t> (area.index)];
                auto target = MouseRouter::makeTarget (kitView, area.bounds, hvd::MouseTarget::Shape::ellipse, item.pad, area.index);
                target.followPedals = ! item.fixed;
                target.chokes = chokesOf (item.pad);
                targets->targets.push_back (std::move (target));
            }
        }
        else
        {
            for (int i = 0; i < padGrid.getNumTiles(); ++i)
            {
                auto target = MouseRouter::makeTarget (padGrid, padGrid.getTileBounds (i).toFloat(), hvd::MouseTarget::Shape::rectangle, i, i);
                target.chokes = chokesOf (i);
                targets->targets.push_back (std::move (target));
            }
        }
    }

    mouse.publish (std::move (targets));
}

void PlayPage::confirmResetLayout()
{
    ui::confirm (this, ko ("기본 배치로"),
                 ko ("모든 패드를 처음 자리로 옮깁니다.\n지금 배치는 킷 화면의 백업으로 되살릴 수 있습니다."),
                 ko ("기본 배치로"), [safe = juce::Component::SafePointer<PlayPage> (this)]
                 {
                     if (safe != nullptr)
                         safe->resetLayout();
                 },
                 true);
}

void PlayPage::resetLayout()
{
    session.keepKitBackup();
    kitlayout::clearAll (session.getKitDocument());
    session.saveKit (false);
    rebuild();
}

void PlayPage::pageShown()
{
    // 다른 화면을 보는 동안 친 것까지 한꺼번에 번쩍이지 않게, 지금까지의 횟수를 본 것으로 친다.
    for (std::size_t i = 0; i < seenHitCounts.size(); ++i)
    {
        seenHitCounts[i] = session.getEngine().getHitCount (static_cast<int> (i));
        seenChokeCounts[i] = session.getEngine().getChokeCount (static_cast<int> (i));
    }

    publishMouseTargets();
}

void PlayPage::pageHidden()
{
    // 배치 편집은 이 화면을 떠나면 끝낸다 (켜 둔 것을 잊고 돌아와 클릭이 안 된다고 느끼지 않게).
    setEditing (false);

    // 다른 화면의 같은 자리를 누를 때 드럼이 울리지 않게 한다.
    mouse.release();
}

void PlayPage::tick()
{
    // 페달 상태에 따라 하이햇의 모양과 이름이 바뀐다 (페달을 떼면 반열림). 타격을 밝히기 전에 정해 둔다.
    if (kitView.isVisible())
    {
        actingPads.clear();

        for (const auto& item : kitView.getItems())
            actingPads.push_back (item.fixed ? item.pad : session.padAfterPedals (item.pad));

        kitView.setActingPads (actingPads);
    }

    // 악보 줄이 나타나거나 사라지면 그림의 자리가 바뀐다 (onRowsChanged). 마우스 자리를 넘기기 전에 정한다.
    stand.update();

    publishMouseTargets();
    mouse.reconcile();

    // 방금 친 패드를 밝힌다. 그림에 따로 없는 패드는 대신 보이는 자리를 밝힌다.
    for (std::size_t i = 0; i < seenHitCounts.size(); ++i)
    {
        const auto pad = static_cast<int> (i);
        const auto count = session.getEngine().getHitCount (pad);

        if (count != seenHitCounts[i])
        {
            seenHitCounts[i] = count;
            const auto strength = 0.35f + 0.65f * session.getEngine().getLastVelocity (pad);
            const auto spot = session.takeMouseSpot (pad);

            padGrid.flash (pad, strength);
            kitView.flash (i < shownAs.size() ? shownAs[i] : pad, strength, spot);
        }

        // 멈춘 패드(오른쪽 단추로 잡은 심벌, 멈춤 키)는 흔들림도 멈춘다.
        if (i < seenChokeCounts.size())
        {
            if (const auto chokes = session.getEngine().getChokeCount (pad); chokes != seenChokeCounts[i])
            {
                seenChokeCounts[i] = chokes;
                kitView.damp (pad);
            }
        }
    }

    // 둘 다 움직인 자리만 스스로 다시 그린다 (가려져 있으면 그리지 않는다).
    padGrid.fade();
    kitView.fade();
    trackStrip.update();
}
