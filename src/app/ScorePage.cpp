#include "ScorePage.h"

#include <algorithm>
#include <cmath>

#include "Format.h"
#include "ScoreImport.h"
#include "core/ScoreEdit.h"

namespace
{

constexpr int maxMenuTakes = 15;       // [연주 가져오기] 메뉴에 올릴 연주 수
constexpr double slowestBpm = 40.0;    // 템포를 절반·두 배로 볼 수 있는 범위
constexpr double fastestBpm = 320.0;

juce::String formatBpm (double bpm)
{
    const auto rounded = std::round (bpm);
    return (std::abs (bpm - rounded) < 0.05 ? juce::String (static_cast<int> (rounded)) : juce::String (bpm, 1)) + " BPM";
}

} // namespace

//==============================================================================
ScorePage::ScorePage (Session& sessionToUse)
    : session (sessionToUse)
{
    documents = std::make_unique<DocumentBar> (makeDocumentSource());
    documents->addMenuItem (ko ("삭제"), [this] { confirmRemove(); }, true);
    addAndMakeVisible (*documents);

    ui::setupButton (*this, playButton, ko ("자동연주"), [this] { togglePlay(); });
    ui::setButtonKind (playButton, ui::ButtonKind::primary);
    playButton.setTooltip (ko ("드럼이 악보대로 칩니다. 마디를 누르면 거기서부터 칩니다"));

    ui::setupButton (*this, importButton, ko ("연주 가져오기"), [this] { showTakeMenu(); });
    importButton.setTooltip (ko ("곡을 틀고 친 연주를 박자에 맞춰 악보로 만듭니다"));

    ui::setupLabel (*this, tempoCaption, ko ("템포"), ui::Text::caption);
    ui::setupButton (*this, halveButton, ko ("절반"), [this] { scaleTempo (0.5); });
    ui::setupButton (*this, doubleButton, ko ("두 배"), [this] { scaleTempo (2.0); });
    halveButton.setTooltip (ko ("음표가 너무 성기게 적혔으면 템포를 절반으로 봅니다"));
    doubleButton.setTooltip (ko ("음표가 너무 촘촘하게 적혔으면 템포를 두 배로 봅니다"));

    ui::setupLabel (*this, barCaption, ko ("마디줄"), ui::Text::caption);
    ui::setupButton (*this, earlierButton, ko ("◀"), [this] { shiftBarLines (-1); });
    ui::setupButton (*this, laterButton, ko ("▶"), [this] { shiftBarLines (1); });
    earlierButton.setTooltip (ko ("마디줄을 한 박 앞으로 옮깁니다"));
    laterButton.setTooltip (ko ("마디줄을 한 박 뒤로 옮깁니다"));

    ui::setupLabel (*this, infoLabel, {}, ui::Text::caption);
    infoLabel.setJustificationType (juce::Justification::centredRight);

    ui::setupLabel (*this, emptyLabel, ko ("악보가 없습니다. 곡을 틀고 친 연주를 가져와 만듭니다."), ui::Text::hint);
    emptyLabel.setJustificationType (juce::Justification::centred);

    addAndMakeVisible (scoreView);
    scoreView.onBarClicked = [this] (int bar) { goToBar (bar); };

    addAndMakeVisible (trackStrip);

    session.addChangeListener (this);
    refresh();
}

ScorePage::~ScorePage()
{
    session.removeChangeListener (this);
}

DocumentBar::Source ScorePage::makeDocumentSource()
{
    const auto currentLabel = [this]
    {
        const auto* score = session.getScores().getCurrent();
        return score != nullptr && ! score->name.empty() ? fromUtf8 (score->name) : session.getScores().getCurrentName();
    };

    DocumentBar::Source source;
    source.noun = ko ("악보");
    source.names = [this] { return session.getScores().getNames(); };
    source.current = [this] { return session.getScores().getCurrentName(); };
    source.select = [this] (const juce::String& name) { return session.selectScore (name); };
    source.label = [this] (const juce::String& file) { return session.getScores().labelOf (file); };
    source.copyName = [currentLabel] { return currentLabel() + ko (" 사본"); };
    source.duplicate = [this] (const juce::String& name) { return session.duplicateScore (name); };
    source.displayName = currentLabel;
    source.renameNote = ko ("목록에 보일 이름을 적으세요. 파일 이름은 그대로입니다.");
    source.rename = [this] (const juce::String& name)
    {
        if (const auto error = session.changeScore ([&name] (hvd::Score& score) { score.name = name.toStdString(); }); error.isNotEmpty())
            ui::showMessage (ko ("이름을 바꾸지 못했습니다"), error);
    };

    // 고른 악보가 없으면 폴더 열기가 악보 폴더를 연다.
    source.file = [this]
    {
        const auto file = session.getScores().getCurrentFile();
        return file != juce::File() ? file : session.getScores().getFolder();
    };
    source.restore = [this] (const juce::File& backup) { return session.restoreScoreBackup (backup); };
    source.backups = &session.getBackups();
    return source;
}

//==============================================================================
void ScorePage::pageShown()
{
    // 밖에서 넣거나 지운 악보 파일이 목록에 보이게 한다.
    hasShown = false;
    refresh();
}

void ScorePage::refresh()
{
    const auto& scores = session.getScores();
    const auto* score = scores.getCurrent();

    if (! hasShown || shownSerial != scores.getSerial())
    {
        hasShown = true;
        shownSerial = scores.getSerial();
        cursorTick = 0.0;
        shownTick = -1.0e9;    // 다음 tick에 재생선이 있는 줄로 넘긴다

        documents->refresh();
        scoreView.setScore (score, shownSerial);
        scoreView.setVisible (score != nullptr);
        emptyLabel.setVisible (score == nullptr);

        juce::String info;

        if (score != nullptr)
        {
            info = formatBpm (score->tempo.bpmAt (0.0)) + ui::separator() + juce::String (score->barCount()) + ko ("마디")
                 + ui::separator() + ko ("음표 ") + ui::withCommas (static_cast<int> (score->notes.size()));

            const auto uncertain = static_cast<int> (std::count_if (score->notes.begin(), score->notes.end(),
                                                                    [] (const hvd::ScoreNote& note) { return (note.flags & hvd::ScoreNote::uncertain) != 0; }));

            if (uncertain > 0)
                info += ui::separator() + ko ("애매한 음표 ") + ui::withCommas (uncertain);
        }

        infoLabel.setText (info, juce::dontSendNotification);
        infoLabel.setTooltip (score != nullptr ? ko ("애매한 음표는 칸의 경계 가까이에서 쳐서 옆 칸일 수 있는 것입니다. 옅게 그립니다") : juce::String());
    }

    updateButtons();
}

void ScorePage::updateButtons()
{
    const auto* score = session.getScores().getCurrent();
    const auto has = score != nullptr;
    const auto bpm = has ? score->tempo.bpmAt (0.0) : 0.0;

    playButton.setButtonText (session.isScoreAutoplaying() ? ko ("멈춤") : ko ("자동연주"));
    playButton.setEnabled (has);
    halveButton.setEnabled (has && bpm * 0.5 >= slowestBpm);
    doubleButton.setEnabled (has && bpm * 2.0 <= fastestBpm);
    earlierButton.setEnabled (has);
    laterButton.setEnabled (has);

    // 악보가 없을 때는 [연주 가져오기]가 이 화면의 주요 버튼이다.
    ui::setButtonKind (importButton, has ? ui::ButtonKind::secondary : ui::ButtonKind::primary);
}

void ScorePage::tick()
{
    trackStrip.update();

    // 악보가 바뀌었으면 다시 그린다 (바뀌었다는 알림이 오기 전이어도, 알림 없이 골라졌어도).
    if (! hasShown || shownSerial != session.getScores().getSerial())
        refresh();

    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
        return;

    // 재생선: 자동연주가 드럼만 치는 중이거나 악보의 곡이 열려 있으면 그 자리, 아니면 누른 마디.
    // 재생선이 옮겨 가면(재생, 곡을 옮김) 그 줄로 넘긴다. 멈춰 있는 동안에는 휠로 넘겨 볼 수 있다.
    const auto live = session.getScorePlayer().isFree() || session.isTrackOfScore();
    const auto tick = live ? session.getScoreTick() : cursorTick;
    scoreView.setPlayhead (tick, tick != shownTick);
    shownTick = tick;
}

//==============================================================================
void ScorePage::togglePlay()
{
    if (session.isScoreAutoplaying())
    {
        session.stopScore();
        return;
    }

    // 지금 재생선부터. 악보의 곡이 열려 있지 않으면 누른 마디부터.
    const auto from = session.isTrackOfScore() ? session.getScoreTick() : cursorTick;

    if (const auto error = session.playScore (from); error.isNotEmpty())
        ui::showMessage (ko ("자동연주를 시작하지 못했습니다"), error);
}

void ScorePage::goToBar (int bar)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
        return;

    const auto tick = static_cast<double> (bar) * static_cast<double> (score->ticksPerBar());
    cursorTick = tick;

    if (session.isScoreAutoplaying())
        session.playScore (tick);
    else if (session.isTrackOfScore())
        session.getTrack().seek (score->secondsOfTick (tick));
}

void ScorePage::scaleTempo (double factor)
{
    if (const auto error = session.changeScore ([factor] (hvd::Score& score) { hvd::scaleTempo (score, factor); }); error.isNotEmpty())
        ui::showMessage (ko ("악보를 고치지 못했습니다"), error);
}

void ScorePage::shiftBarLines (int beats)
{
    if (const auto error = session.changeScore ([beats] (hvd::Score& score) { hvd::shiftBarLines (score, beats); }); error.isNotEmpty())
        ui::showMessage (ko ("악보를 고치지 못했습니다"), error);
}

void ScorePage::importTake (const PracticeTake& take)
{
    const ui::WaitCursor wait;

    if (const auto error = importTakeAsScore (session, take); error.isNotEmpty())
        ui::showMessage (ko ("악보를 만들지 못했습니다"), error);
}

const std::vector<PracticeTake>& ScorePage::findRecentTakes()
{
    // 최근 로그부터 읽어 연주를 모은다 (파일 이름이 날짜·시각이라 이름 순이 곧 시간 순이다).
    session.flushPlayLog();
    juce::StringArray logs;
    const auto folder = session.getPlayLogFolder();

    if (folder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "play-*.jsonl", juce::File::findFiles))
            logs.add (entry.getFile().getFileName());

    logs.sort (true);
    menuTakes.clear();

    const ui::WaitCursor wait;

    for (int i = logs.size(); --i >= 0 && static_cast<int> (menuTakes.size()) < maxMenuTakes;)
    {
        auto takes = readPracticeTakes (folder.getChildFile (logs[i]));

        for (auto take = takes.rbegin(); take != takes.rend() && static_cast<int> (menuTakes.size()) < maxMenuTakes; ++take)
            menuTakes.push_back (std::move (*take));
    }

    return menuTakes;
}

void ScorePage::showTakeMenu()
{
    findRecentTakes();
    juce::PopupMenu menu;

    if (menuTakes.empty())
        menu.addItem (ko ("곡을 틀고 친 연주가 없습니다"), false, false, [] {});

    const auto now = juce::Time::getCurrentTime();

    for (std::size_t i = 0; i < menuTakes.size(); ++i)
    {
        const auto& take = menuTakes[i];
        const auto title = session.getBackings().getOriginalFile (take.song).getFileNameWithoutExtension();
        menu.addItem (title + ui::separator() + ui::formatWhen (take.time, now) + ui::separator() + ui::withCommas (take.numPlayed) + ko ("타"),
                      [this, i]
                      {
                          if (i < menuTakes.size())
                              importTake (menuTakes[i]);
                      });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&importButton));
}

void ScorePage::confirmRemove()
{
    if (session.getScores().getCurrent() == nullptr)
        return;

    ui::confirm (this, ko ("악보 삭제"), ko ("지금 악보를 지웁니다. 되돌리기용 백업은 남습니다."), ko ("삭제"),
                 [this]
                 {
                     if (const auto error = session.removeScore(); error.isNotEmpty())
                         ui::showMessage (ko ("악보를 지우지 못했습니다"), error);
                 },
                 true);
}

//==============================================================================
void ScorePage::paint (juce::Graphics& g)
{
    // 악보를 놓은 칸: 오목한 면
    const auto& t = ui::theme();
    g.setColour (t.surfaceSunken);
    g.fillRoundedRectangle (sheet.toFloat(), t.panelRadius);
}

void ScorePage::resized()
{
    auto area = getLocalBounds();

    // 윗줄: 악보 고르기, 오른쪽에 템포 · 마디 수
    auto top = area.removeFromTop (ui::space::control);
    documents->setBounds (top.removeFromLeft (juce::jmin (documents->getIdealWidth(), top.getWidth())));
    top.removeFromLeft (ui::space::large);
    infoLabel.setBounds (top);

    // 도구 줄
    area.removeFromTop (ui::space::small);
    auto tools = area.removeFromTop (ui::space::control);
    playButton.setBounds (tools.removeFromLeft (92));
    tools.removeFromLeft (ui::space::small);
    importButton.setBounds (tools.removeFromLeft (116));

    laterButton.setBounds (tools.removeFromRight (36));
    tools.removeFromRight (ui::space::tight);
    earlierButton.setBounds (tools.removeFromRight (36));
    barCaption.setBounds (tools.removeFromRight (ui::textWidth (barCaption) + ui::space::medium));
    tools.removeFromRight (ui::space::large);
    doubleButton.setBounds (tools.removeFromRight (60));
    tools.removeFromRight (ui::space::tight);
    halveButton.setBounds (tools.removeFromRight (60));
    tempoCaption.setBounds (tools.removeFromRight (ui::textWidth (tempoCaption) + ui::space::medium));

    // 아래 줄: 반주 (연주 화면과 같은 자리)
    trackStrip.setBounds (area.removeFromBottom (48).removeFromTop (ui::space::control));

    area.removeFromTop (ui::space::small);
    area.removeFromBottom (ui::space::small);
    sheet = area;
    scoreView.setBounds (area.reduced (ui::space::small, ui::space::small));
    emptyLabel.setBounds (area);
}
