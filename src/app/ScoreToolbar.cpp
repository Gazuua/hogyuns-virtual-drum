#include "ScoreToolbar.h"

#include <algorithm>
#include <cmath>

namespace
{

constexpr double slowestBpm = 40.0;    // 템포를 절반·두 배로 볼 수 있는 범위
constexpr double fastestBpm = 320.0;

juce::String bpmText (double bpm)
{
    const auto rounded = std::round (bpm);
    return std::abs (bpm - rounded) < 0.05 ? juce::String (static_cast<int> (rounded)) : juce::String (bpm, 1);
}

} // namespace

ScoreToolbar::ScoreToolbar (Session& sessionToUse)
    : session (sessionToUse)
{
    const auto call = [] (std::function<void()>& callback) { return [&callback] { if (callback != nullptr) callback(); }; };

    loopChip.onClick = call (onLoop);
    addAndMakeVisible (loopChip);

    recordButton.onClick = call (onRecord);
    addAndMakeVisible (recordButton);

    ui::setupButton (*this, importButton, ko ("연주 가져오기"), call (onImport));
    ui::setButtonIcon (importButton, ui::Icon::importIn);
    importButton.setTooltip (ko ("곡을 틀고 친 연주를 박자에 맞춰 악보로 만듭니다"));

    addAndMakeVisible (target);

    // 박자 고치기: 메뉴가 아니라 작은 창 (템포 절반 · 두 배, 마디줄 한 박 일찍 · 늦게, 되돌리기). 여러 번 눌러도 닫히지 않는다.
    tempoButton.setButtonText (ko ("박자 고치기"));
    ui::setButtonIcon (tempoButton, ui::Icon::tempo);
    tempoButton.onClick = call (onTempoFix);
    tempoButton.setTooltip (ko ("가져온 악보의 박이 어긋났을 때: 템포를 절반 · 두 배로, 마디줄을 한 박씩"));
    addAndMakeVisible (tempoButton);

    ui::setupButton (*this, editButton, ko ("편집"), call (onEdit));
    ui::setButtonIcon (editButton, ui::Icon::edit);
    editButton.setTooltip (ko ("악보를 눌러 음표를 넣고 뺍니다"));

    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void ScoreToolbar::update (const State& state)
{
    loopChip.setToggleState (state.looping, juce::dontSendNotification);
    loopChip.setEnabled (state.canLoop);
    loopChip.setTooltip (state.canLoop || state.looping
                             ? ko ("고른 마디만 되풀이해 듣습니다. 자동연주와 받아 적기가 그 마디들을 돕니다")
                             : ko ("줄 위쪽의 마디 번호를 끌어 마디를 고르면 켤 수 있습니다"));

    recordButton.update();
    const auto targetChanged = target.update (state.recordFromTick);

    importButton.setEnabled (! state.recording);
    editButton.setEnabled (state.hasScore && ! state.recording);
    tempoButton.setEnabled (state.hasScore && ! state.recording);
    tempoButton.setToggleState (state.tempoFixOpen, juce::dontSendNotification);

    // 악보가 없으면 쓸 수 없는 것은 숨긴다 (빈 화면의 [새 악보] · [연주 가져오기]가 할 일을 보인다).
    // [받아 적기]는 적을 곳이 있을 때만 (곡이 열려 있으면 그 곡의 새 악보).
    const auto shownOf = [this]
    {
        return (loopChip.isVisible() ? 1 : 0) | (recordButton.isVisible() ? 2 : 0) | (importButton.isVisible() ? 4 : 0) | (editButton.isVisible() ? 8 : 0);
    };

    const auto shown = shownOf();
    loopChip.setVisible (state.hasScore);
    editButton.setVisible (state.hasScore);
    tempoButton.setVisible (state.hasScore);
    importButton.setVisible (state.hasScore || state.recording);
    recordButton.setVisible (state.recording || session.getScoreRecordingTarget() != Session::ScoreRecording::none);

    if (shown != shownOf() || targetChanged)
        resized();
}

void ScoreToolbar::resized()
{
    auto area = getLocalBounds();
    const auto centred = [&area] (int width) { return juce::Rectangle<int> (width, ui::size::control).withCentre ({ 0, area.getCentreY() }); };
    const auto takeLeft = [&] (juce::Component& component, int width, int gapAfter)
    {
        component.setBounds (centred (width).withX (area.getX()));
        area.removeFromLeft (width + gapAfter);
    };
    const auto takeRight = [&] (juce::Component& component, int width, int gapBefore)
    {
        component.setBounds (centred (width).withX (area.getRight() - width));
        area.removeFromRight (width + gapBefore);
    };

    if (editButton.isVisible())
        takeRight (editButton, ui::idealButtonWidth (editButton), ui::space::small);

    if (tempoButton.isVisible())
        takeRight (tempoButton, tempoButton.getIdealWidth(), ui::space::large);

    if (loopChip.isVisible())
        takeLeft (loopChip, loopChip.getIdealWidth(), ui::space::small);

    if (recordButton.isVisible())
        takeLeft (recordButton, recordButton.getIdealWidth(), 0);

    // 나눔선 (자리만 잡고 paint에서 긋는다)
    dividerX = -1;

    if (importButton.isVisible())
    {
        if (recordButton.isVisible())
        {
            dividerX = area.getX() + 10;
            area.removeFromLeft (21);
        }

        takeLeft (importButton, ui::idealButtonWidth (importButton), ui::space::large);
    }
    else
    {
        area.removeFromLeft (ui::space::large);
    }

    // 받아 적는 곳: 남는 자리에 다 들어갈 때만. 모자라면 "덮어쓰기 끔"을 빼 본다.
    target.setCompact (false);
    auto wanted = target.getIdealWidth();

    if (wanted > area.getWidth())
    {
        target.setCompact (true);
        wanted = target.getIdealWidth();
    }

    target.setVisible (wanted > 0 && wanted <= area.getWidth());
    target.setBounds (area.withWidth (juce::jmin (wanted, area.getWidth())));
}

void ScoreToolbar::paint (juce::Graphics& g)
{
    if (dividerX >= 0)
    {
        g.setColour (ui::theme().line);
        g.fillRect (dividerX, getHeight() / 2 - 10, 1, 20);
    }
}

//==============================================================================
TempoFixPanel::TempoFixPanel (Session& sessionToUse, std::shared_ptr<FirstBeatMemory> memoryToUse)
    : session (sessionToUse),
      memory (memoryToUse != nullptr ? std::move (memoryToUse) : std::make_shared<FirstBeatMemory>())
{
    ui::setupButton (*this, undoButton, ko ("되돌리기"), [this] { if (onUndo != nullptr) onUndo(); refresh(); });
    ui::setButtonKind (undoButton, ui::ButtonKind::quiet);
    ui::setButtonIcon (undoButton, ui::Icon::undo);
    undoButton.setTooltip (ko ("되돌리기 (Ctrl+Z)"));

    const auto setup = [this] (ValueButton& button, const char* text, const char* tip, std::function<void()> action)
    {
        ui::setupButton (*this, button, ko (text), [this, action] { action(); refresh(); });
        button.setTooltip (ko (tip));
    };

    setup (halveButton, "절반", "음표가 너무 성기게 적혔으면 템포를 절반으로 봅니다", [this] { if (onScaleTempo != nullptr) onScaleTempo (0.5); });
    setup (doubleButton, "두 배", "음표가 너무 촘촘하게 적혔으면 템포를 두 배로 봅니다", [this] { if (onScaleTempo != nullptr) onScaleTempo (2.0); });
    setup (earlierButton, "한 박 일찍", "마디줄을 한 박 앞으로: 첫 박이 곡에서 한 박 이른 자리로 갑니다", [this] { shiftBarLines (-1); });
    setup (laterButton, "한 박 늦게", "마디줄을 한 박 뒤로: 첫 박이 곡에서 한 박 늦은 자리로 갑니다", [this] { shiftBarLines (1); });

    setSize (360, 12 + 24 + 12 + ui::size::control + 6 + ui::size::control + 12);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    refresh();
    startTimerHz (4);
}

TempoFixPanel::~TempoFixPanel()
{
    stopTimer();
}

void TempoFixPanel::refresh()
{
    // 띄운 화면이 없어졌으면 (프로그램을 끄는 중) Session을 건드리지 않는다.
    if (owner == nullptr && ownerGiven)
    {
        stopTimer();
        return;
    }

    ownerGiven = ownerGiven || owner != nullptr;
    const auto* score = session.getScores().getCurrent();
    const auto usable = score != nullptr && ! session.isScoreRecording();
    const auto bpm = score != nullptr ? score->tempo.bpmAt (0.0) : 0.0;

    // 머리 줄: 템포와 (곡이 이어진 악보면) 첫 박의 자리
    auto text = score != nullptr ? bpmText (bpm) + " BPM" : juce::String();
    firstBeat.reset();

    if (score != nullptr && score->hasSong())
    {
        firstBeat = firstBeatOf (*score);
        const auto shown = std::abs (*firstBeat) < 0.005 ? 0.0 : *firstBeat;    // "-0.00초"가 되지 않게
        text << ko (" · 첫 박 ") << juce::String (shown, 2) << ko ("초");
    }

    expectedFirstBeat.reset();

    if (text != summary)
    {
        summary = text;
        repaint();
    }

    halveButton.value = bpm * 0.5 >= slowestBpm ? bpmText (bpm * 0.5) : juce::String();
    doubleButton.value = bpm * 2.0 <= fastestBpm ? bpmText (bpm * 2.0) : juce::String();
    halveButton.setEnabled (usable && bpm * 0.5 >= slowestBpm);
    doubleButton.setEnabled (usable && bpm * 2.0 <= fastestBpm);
    earlierButton.setEnabled (usable);
    laterButton.setEnabled (usable);
    undoButton.setEnabled (session.getScores().canUndo() && ! session.isScoreRecording());

    for (auto* button : { &halveButton, &doubleButton })
        button->repaint();
}

void TempoFixPanel::shiftBarLines (int beats)
{
    expectedFirstBeat.reset();

    if (const auto* score = session.getScores().getCurrent(); score != nullptr && firstBeat.has_value())
        expectedFirstBeat = score->secondsOfTick (score->tickOfSeconds (*firstBeat) + static_cast<double> (beats) * hvd::ticksPerBeat);

    if (onShiftBarLines != nullptr)
        onShiftBarLines (beats);
}

double TempoFixPanel::firstBeatOf (const hvd::Score& score)
{
    // 박 격자의 이름: 악보 파일, 박자표, 기준점들. 마디줄의 자리는 이것으로 정해진다.
    const auto file = session.getScores().getCurrentFile().getFullPathName();
    auto grid = file + "|" + juce::String (score.beatsPerBar());

    for (const auto& anchor : score.tempo.getAnchors())
        grid << "|" << juce::String (anchor.seconds, 6) << "," << juce::String (anchor.beat, 6) << "," << juce::String (anchor.bpm, 6);

    const auto perBar = static_cast<double> (score.ticksPerBar());
    const auto barLineNear = [&score, perBar] (double seconds)
    {
        // 가장 가까운 마디줄 (한가운데면 앞의 것)
        return score.secondsOfTick (std::ceil (score.tickOfSeconds (seconds) / perBar - 0.5) * perBar);
    };

    auto& seen = memory->shown;
    const auto known = std::find_if (seen.begin(), seen.end(), [&grid] (const auto& entry) { return entry.first == grid; });
    double seconds = 0.0;

    if (grid == memory->lastGrid)
        seconds = memory->lastSeconds;                      // 바뀐 것 없음
    else if (expectedFirstBeat.has_value())
        seconds = barLineNear (*expectedFirstBeat);         // 마디줄을 옮겼다: 옮긴 만큼 간 마디줄
    else if (known != seen.end())
        seconds = known->second;                            // 되돌리기 · 다시 하기로 전에 본 격자
    else if (file == memory->lastFile && memory->lastGrid.isNotEmpty())
        seconds = barLineNear (memory->lastSeconds);        // 템포 절반 · 두 배 등: 보던 첫 박에 가장 가까운 마디줄
    else
    {
        // 처음 보는 악보: 곡의 처음(0초) 뒤 첫 마디줄
        const auto bar = std::max (0.0, std::ceil (score.tickOfSeconds (0.0) / perBar - 1.0e-9));
        seconds = score.secondsOfTick (bar * perBar);
    }

    if (known != seen.end())
        seen.erase (known);

    seen.emplace_back (grid, seconds);

    if (seen.size() > 256)
        seen.erase (seen.begin());

    memory->lastFile = file;
    memory->lastGrid = grid;
    memory->lastSeconds = seconds;
    return seconds;
}

void TempoFixPanel::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    auto area = getLocalBounds().reduced (14, 12);
    auto head = area.removeFromTop (24);

    const auto titleFont = ui::font (ui::type::heading, true);
    g.setColour (t.text);
    g.setFont (titleFont);
    g.drawText (ko ("박자 고치기"), head.removeFromLeft (ui::textWidth (titleFont, ko ("박자 고치기"))), juce::Justification::centredLeft, false);
    head.removeFromLeft (8);
    head.removeFromRight (undoButton.getWidth() + 4);
    g.setColour (t.muted);
    g.setFont (ui::numberFont (ui::type::caption));
    g.drawText (summary, head, juce::Justification::centredLeft, true);

    area.removeFromTop (12);
    g.setFont (ui::font (ui::type::caption));
    g.drawText (ko ("템포"), area.removeFromTop (ui::size::control).removeFromLeft (46), juce::Justification::centredLeft, false);
    area.removeFromTop (6);
    g.drawText (ko ("마디줄"), area.removeFromTop (ui::size::control).removeFromLeft (46), juce::Justification::centredLeft, false);
}

void TempoFixPanel::resized()
{
    auto area = getLocalBounds().reduced (14, 12);
    auto head = area.removeFromTop (24);
    undoButton.setBounds (head.removeFromRight (ui::idealButtonWidth (undoButton)).withSizeKeepingCentre (ui::idealButtonWidth (undoButton), 24));

    area.removeFromTop (12);
    const auto row = [&area] (juce::Button& left, juce::Button& right)
    {
        auto line = area.removeFromTop (ui::size::control).withTrimmedLeft (46 + 6);
        const auto half = (line.getWidth() - 6) / 2;
        left.setBounds (line.removeFromLeft (half));
        line.removeFromLeft (6);
        right.setBounds (line);
        area.removeFromTop (6);
    };

    row (halveButton, doubleButton);
    row (earlierButton, laterButton);
}

void TempoFixPanel::ValueButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    // 이름은 보통 글자, 값은 옅은 숫자 글꼴: [절반 60]
    const auto& t = ui::theme();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);

    const auto nameFont = ui::font (ui::type::body), valueFont = ui::numberFont (ui::type::caption);
    const auto nameWidth = ui::textWidth (nameFont, getButtonText());
    const auto valueWidth = value.isNotEmpty() ? 6 + ui::textWidth (valueFont, value) : 0;
    auto area = getLocalBounds().withSizeKeepingCentre (juce::jmin (getWidth() - 8, nameWidth + valueWidth), getHeight());

    g.setColour (isEnabled() ? t.text : t.disabledText);
    g.setFont (nameFont);
    g.drawText (getButtonText(), area.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);

    if (value.isNotEmpty())
    {
        area.removeFromLeft (6);
        g.setColour (isEnabled() ? t.muted : t.disabledText);
        g.setFont (valueFont);
        g.drawText (value, area, juce::Justification::centredLeft, false);
    }
}
