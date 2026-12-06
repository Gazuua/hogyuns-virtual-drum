#include "ComponentGallery.h"

#include "AppMark.h"
#include "NumberField.h"
#include "Ui.h"

namespace
{

/** 팝업 메뉴 한 장을 LookAndFeel로 그린다 (진짜 메뉴 창은 화면 찍기에 담기지 않는다). */
class MenuPicture final : public juce::Component
{
public:
    struct Item
    {
        juce::String text, shortcut;
        bool ticked = false, highlighted = false, separator = false, active = true, submenu = false;
    };

    MenuPicture (juce::String headerText, std::vector<Item> itemsToShow)
        : header (std::move (headerText)), items (std::move (itemsToShow))
    {
        setInterceptsMouseClicks (false, false);
    }

    int getIdealHeight() const
    {
        auto height = 2 * 4 + (header.isNotEmpty() ? 26 : 0);

        for (const auto& item : items)
            height += item.separator ? 9 : 28;

        return height;
    }

    void paint (juce::Graphics& g) override
    {
        auto& lf = dynamic_cast<ui::LookAndFeel&> (getLookAndFeel());
        lf.drawPopupMenuBackground (g, getWidth(), getHeight());

        auto area = getLocalBounds().reduced (4);

        if (header.isNotEmpty())
            lf.drawPopupMenuSectionHeader (g, area.removeFromTop (26), header);

        for (const auto& item : items)
        {
            const auto row = area.removeFromTop (item.separator ? 9 : 28);
            lf.drawPopupMenuItem (g, row, item.separator, item.active, item.highlighted, item.ticked, item.submenu,
                                  item.text, item.shortcut, nullptr, nullptr);
        }
    }

private:
    juce::String header;
    std::vector<Item> items;
};

/** 툴팁 한 장. */
class TooltipPicture final : public juce::Component
{
public:
    explicit TooltipPicture (juce::String textToShow) : text (std::move (textToShow))    { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        getLookAndFeel().drawTooltip (g, text, getWidth(), getHeight());
    }

    juce::String text;
};

class Gallery final : public juce::Component
{
public:
    Gallery()
    {
        // 탭
        for (int i = 0; i < 7; ++i)
        {
            static const char* const names[] = { "연주", "킷", "키 배열", "믹서", "반주 · 녹음", "악보", "연습 기록" };
            auto& tab = tabs[static_cast<std::size_t> (i)];
            ui::setupButton (*this, tab, ko (names[i]), {});
            ui::setButtonKind (tab, ui::ButtonKind::tab);
            tab.setToggleState (i == 5, juce::dontSendNotification);
        }

        // 상태 등
        ui::StatusLamp::State count;
        count.text = ko ("한 마디 세는 중");
        count.beats = 4;
        count.beat = 2;
        lamps[0].setState (count);

        ui::StatusLamp::State recording;
        recording.kind = ui::StatusLamp::Kind::record;
        recording.text = ko ("받아 적는 중");
        recording.tail = ko ("37타");
        lamps[1].setState (recording);

        ui::StatusLamp::State recordingStop;
        recordingStop.kind = ui::StatusLamp::Kind::record;
        recordingStop.text = ko ("녹음 중");
        lamps[2].setState (recordingStop);
        lamps[2].setStop (true, ko ("녹음 멈춤"));

        auto more = recording;
        more.more = 1;
        lamps[3].setState (more);
        lamps[3].setStop (true, ko ("받아 적기 마치기"));

        ui::StatusLamp::State video;
        video.icon = ui::Icon::video;
        video.text = ko ("영상 만드는 중");
        video.tail = "42%";
        video.progress = 0.42f;
        lamps[4].setState (video);
        lamps[4].setStop (true, ko ("영상 만들기 취소"));

        for (auto& lamp : lamps)
            addAndMakeVisible (lamp);

        // 버튼
        const auto button = [this] (juce::TextButton& b, const char* text, ui::ButtonKind kind, std::optional<ui::Icon> icon)
        {
            ui::setupButton (*this, b, ko (text), {});
            ui::setButtonKind (b, kind);

            if (icon.has_value())
                ui::setButtonIcon (b, *icon);
        };

        button (primary, "완료", ui::ButtonKind::primary, ui::Icon::check);
        button (secondary, "복제", ui::ButtonKind::secondary, ui::Icon::copy);
        button (quiet, "백업", ui::ButtonKind::quiet, ui::Icon::clock);
        button (danger, "삭제", ui::ButtonKind::danger, ui::Icon::trash);
        button (record, "받아 적기", ui::ButtonKind::record, std::nullopt);
        button (recordingButton, "마치기", ui::ButtonKind::recording, std::nullopt);
        button (disabled, "붙이기", ui::ButtonKind::secondary, ui::Icon::paste);
        disabled.setEnabled (false);
        button (disabledPrimary, "완료", ui::ButtonKind::primary, std::nullopt);
        disabledPrimary.setEnabled (false);
        button (toggled, "구간 반복", ui::ButtonKind::secondary, ui::Icon::loop);
        toggled.setToggleState (true, juce::dontSendNotification);

        for (auto* icon : { &playButton, &startButton, &gearButton, &moreButton })
            addAndMakeVisible (*icon);

        autoplay.setText (ko ("자동연주"));
        autoplay.setIcon (ui::Icon::play);
        autoplay.setKind (ui::ButtonKind::secondary);
        autoplay.setMenuText (ko ("악기"), ko ("전부"));
        addAndMakeVisible (autoplay);

        videoSplit.setText (ko ("영상 만들기"));
        videoSplit.setIcon (ui::Icon::video);
        videoSplit.setKind (ui::ButtonKind::secondary);
        videoSplit.setMenuText ({}, ko ("가로"));
        addAndMakeVisible (videoSplit);

        recordSplit.setText (ko ("받아 적기"));
        recordSplit.setKind (ui::ButtonKind::record);
        addAndMakeVisible (recordSplit);

        // 켜고 끄기
        scoreChip.setButtonText (ko ("악보"));
        scoreChip.setToggleState (true, juce::dontSendNotification);
        namesChip.setButtonText (ko ("이름 · 키"));
        loopChip.setButtonText (ko ("구간 0:15–0:27"));
        loopChip.setToggleState (true, juce::dontSendNotification);
        metronomeOn.setButtonText (ko ("메트로놈"));
        metronomeOn.setToggleState (true, juce::dontSendNotification);
        metronomeOn.setTailWidth (4 * 6 + 3 * 4);
        metronomeOn.paintTail = [] (juce::Graphics& g, juce::Rectangle<int> area)
        {
            const auto& t = ui::theme();
            auto x = static_cast<float> (area.getX());

            for (int i = 0; i < 4; ++i, x += 10.0f)
            {
                g.setColour (i == 1 ? t.flame : t.faint);
                g.fillEllipse (x, static_cast<float> (area.getCentreY()) - 3.0f, 6.0f, 6.0f);
            }
        };
        metronomeOff.setButtonText (ko ("메트로놈"));

        for (auto* chip : { &scoreChip, &namesChip, &loopChip, &metronomeOn, &metronomeOff })
            addAndMakeVisible (*chip);

        ui::setupToggle (*this, countIn, ko ("카운트인"), {}, true);
        ui::setToggleStyle (countIn, ui::ToggleStyle::checkbox);
        ui::setupToggle (*this, replace, ko ("덮어쓰기"), {}, false);
        ui::setToggleStyle (replace, ui::ToggleStyle::checkbox);
        ui::setupToggle (*this, portrait, ko ("세로"), {}, true);
        ui::setupToggle (*this, portraitOff, ko ("음표 색"), {}, false);
        ui::setupToggle (*this, disabledToggle, ko ("꺼짐"), {}, true);
        disabledToggle.setEnabled (false);

        ui::setupSegmented (*this, viewSegments, { ko ("타일"), ko ("드럼 세트") }, 301, {});
        ui::setButtonIcon (viewSegments[0], ui::Icon::grid);
        ui::setButtonIcon (viewSegments[1], ui::Icon::drum);
        viewSegments[1].setToggleState (true, juce::dontSendNotification);

        ui::setupSegmented (*this, gridSegments, { ko ("8분"), ko ("16분"), ko ("셋잇단") }, 302, {});
        gridSegments[1].setToggleState (true, juce::dontSendNotification);

        // 슬라이더 · 칸 · 칩
        ui::setupSlider (*this, volume, 0.0, 2.0, 0.01, 1.0, {}, 2);
        volume.setValue (1.6, juce::dontSendNotification);
        volume.setTextValueSuffix ({});
        ui::setupSlider (*this, pitch, -12.0, 12.0, 1.0, 0.0, ko (" 반음"), 0);
        ui::setupSlider (*this, disabledSlider, 0.0, 1.0, 0.01, 0.4);
        disabledSlider.setEnabled (false);

        combo.addItem (ko ("데모 악보"), 1);
        combo.addItem (ko ("데모 악보 사본"), 2);
        combo.setSelectedId (1, juce::dontSendNotification);
        ui::setupCombo (*this, combo, {});

        editor.setText (ko ("새 악보"));
        ui::noFocus (editor);
        addAndMakeVisible (editor);

        ui::setTextStyle (tempo, ui::Text::number);
        tempo.setValue (120);
        addAndMakeVisible (tempo);

        uncertain.setText (ko ("애매한 음표 3"));
        uncertain.setIcon (ui::Icon::warning);
        uncertain.setNavigation (true);
        overwrite.setText (ko ("덮어쓰기 켬"));
        recordChip.setText (ko ("이 악보에 더하기"));
        recordChip.setIcon (ui::Icon::flag);
        neutralChip.setText (ko ("10마디부터"));

        for (auto* chip : { &uncertain, &overwrite, &recordChip, &neutralChip })
            addAndMakeVisible (*chip);

        // 알림 · 툴팁 · 메뉴
        for (auto* toast : { &toastInfo, &toastWarning, &toastDone })
            addAndMakeVisible (*toast);

        addAndMakeVisible (tooltip);
        addAndMakeVisible (menuVoices);
        addAndMakeVisible (menuRecord);

        setSize (1440, 1000);
    }

    void resized() override
    {
        // 칸 하나 = 448 폭. 세 줄로.
        constexpr int x0 = 24, x1 = 496, x2 = 968;

        // 1. 탭 · 상태 등
        {
            auto bar = juce::Rectangle<int> (x0 + 16, 80, 416, 40).withTrimmedLeft (10 + 24 + 8);

            for (auto& tab : tabs)
            {
                const auto width = ui::textWidth (ui::font (ui::type::body, true), tab.getButtonText()) + 16;
                ui::setCompact (tab, true);
                tab.setBounds (bar.removeFromLeft (width));
            }

            auto y = 132;
            auto x = x0 + 16;

            for (auto& lamp : lamps)
            {
                const auto width = lamp.getIdealWidth();

                if (x + width > x0 + 432)
                {
                    x = x0 + 16;
                    y += 38;
                }

                lamp.setBounds (x, y, width, ui::size::lamp);
                x += width + 8;
            }
        }

        // 2. 버튼
        {
            const auto place = [] (juce::Component& c, int x, int y, int w) { c.setBounds (x, y, w, ui::size::control); };
            auto x = x1 + 16;

            for (auto* b : { &primary, &secondary, &quiet, &danger })
            {
                place (*b, x, 80, ui::idealButtonWidth (*b));
                x += juce::jmax (ui::idealButtonWidth (*b), 92) + 12;
            }

            x = x1 + 16;

            for (auto* b : { &record, &recordingButton, &disabled, &disabledPrimary })
            {
                place (*b, x, 136, ui::idealButtonWidth (*b));
                x += juce::jmax (ui::idealButtonWidth (*b), 80) + 12;
            }

            x = x1 + 16;
            place (toggled, x, 192, ui::idealButtonWidth (toggled));
            x += ui::idealButtonWidth (toggled) + 16;

            for (auto* b : { &playButton, &startButton, &gearButton, &moreButton })
            {
                b->setBounds (x, 192, ui::size::control, ui::size::control);
                x += ui::size::control + 8;
            }

            autoplay.setBounds (x1 + 16, 248, autoplay.getIdealWidth(), ui::size::control);
            videoSplit.setBounds (autoplay.getRight() + 12, 248, videoSplit.getIdealWidth(), ui::size::control);
            recordSplit.setBounds (videoSplit.getRight() + 12, 248, recordSplit.getIdealWidth(), ui::size::control);

            // 칸을 넘으면 윗줄(아이콘 버튼 줄)의 오른쪽 끝으로
            if (recordSplit.getRight() > x1 + 432)
                recordSplit.setBounds (x1 + 432 - recordSplit.getIdealWidth(), 192, recordSplit.getIdealWidth(), ui::size::control);
        }

        // 3. 켜고 끄기
        {
            auto x = x2 + 16;

            for (auto* chip : { &scoreChip, &namesChip, &loopChip })
            {
                chip->setBounds (x, 80, chip->getIdealWidth(), ui::size::control);
                x += chip->getIdealWidth() + 8;
            }

            metronomeOn.setBounds (x2 + 16, 120, metronomeOn.getIdealWidth(), ui::size::control);
            metronomeOff.setBounds (metronomeOn.getRight() + 8, 120, metronomeOff.getIdealWidth(), ui::size::control);

            countIn.setBounds (x2 + 16, 160, ui::idealButtonWidth (countIn), 24);
            replace.setBounds (countIn.getRight() + 16, 160, ui::idealButtonWidth (replace), 24);
            portrait.setBounds (replace.getRight() + 16, 160, ui::idealButtonWidth (portrait), 24);
            portraitOff.setBounds (portrait.getRight() + 16, 160, ui::idealButtonWidth (portraitOff), 24);
            disabledToggle.setBounds (portraitOff.getRight() + 16, 160, ui::idealButtonWidth (disabledToggle), 24);

            x = x2 + 16;

            for (auto& segment : viewSegments)
            {
                segment.setBounds (x, 200, ui::idealButtonWidth (segment), ui::size::control);
                x = segment.getRight();
            }

            x += 16;

            for (auto& segment : gridSegments)
            {
                segment.setBounds (x, 200, ui::idealButtonWidth (segment), ui::size::control);
                x = segment.getRight();
            }
        }

        // 4. 슬라이더 · 칸 · 칩
        {
            volume.setBounds (x0 + 72, 352, 360, ui::size::control);
            pitch.setBounds (x0 + 72, 390, 360, ui::size::control);
            disabledSlider.setBounds (x0 + 72, 428, 360, ui::size::control);
            combo.setBounds (x0 + 16, 472, 200, ui::size::control);
            editor.setBounds (x0 + 232, 472, 200, ui::size::control);
            tempo.setBounds (x0 + 16, 512, 110, ui::size::control);

            auto x = x0 + 140;

            for (auto* chip : { &uncertain, &overwrite })
            {
                chip->setBounds (x, 512, chip->getIdealWidth(), 28);
                x += chip->getIdealWidth() + 8;
            }

            recordChip.setBounds (x0 + 16, 556, recordChip.getIdealWidth(), 26);
            neutralChip.setBounds (recordChip.getRight() + 8, 552, neutralChip.getIdealWidth(), 26);
        }

        // 5. 알림 · 툴팁 · 메뉴
        {
            auto y = 352;

            for (auto* toast : { &toastInfo, &toastWarning, &toastDone })
            {
                toast->setBounds (x1 + 16, y, juce::jmin (416, toast->getIdealWidth()), ui::size::toast);
                y += 46;
            }

            tooltip.setBounds (x1 + 16, y + 4, 230, 26);
        }

        {
            menuVoices.setBounds (x2 + 16, 352, 200, menuVoices.getIdealHeight());
            menuRecord.setBounds (x2 + 232, 352, 200, menuRecord.getIdealHeight());
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = ui::theme();
        g.fillAll (t.background);

        g.setColour (t.text);
        g.setFont (ui::font (ui::type::title, true));
        g.drawText (ko ("무대 2 · 부품"), 24, 10, 200, 28, juce::Justification::centredLeft, false);
        g.setColour (t.muted);
        g.setFont (ui::font (ui::type::caption));
        g.drawText (ko ("테마 ") + t.id + ko (" · 반경 6 / 8 / 10 / 12 · 맑은 고딕, 숫자는 Segoe UI · 아이콘 24 격자 선 1.75"),
                    200, 10, 900, 28, juce::Justification::centredLeft, false);

        const auto card = [&g, &t] (int x, int y, int w, int h, const char* title)
        {
            ui::fillPanel (g, juce::Rectangle<int> (x, y, w, h));
            g.setColour (t.text);
            g.setFont (ui::font (ui::type::section, true));
            g.drawText (ko (title), x + 16, y + 8, w - 32, 22, juce::Justification::centredLeft, false);
        };

        const auto caption = [&g, &t] (const juce::Component& c, const char* text)
        {
            g.setColour (t.muted);
            g.setFont (ui::font (ui::type::small));
            g.drawText (ko (text), c.getX(), c.getBottom() + 4, juce::jmax (c.getWidth(), 200), 16, juce::Justification::centredLeft, false);
        };

        card (24, 48, 448, 250, "탭 · 상태 등");
        card (496, 48, 448, 250, "버튼");
        card (968, 48, 448, 250, "켜고 끄기");
        card (24, 314, 448, 274, "슬라이더 · 값 칸 · 칩");
        card (496, 314, 448, 274, "알림 · 툴팁");
        card (968, 314, 448, 274, "메뉴");
        card (24, 604, 920, 380, "아이콘");
        card (968, 604, 448, 380, "글자 · 색");

        // 탭 띠와 마크 자리
        {
            const auto band = juce::Rectangle<int> (24 + 16, 80, 416, 40);
            g.setColour (t.edge);
            g.fillRoundedRectangle (band.toFloat(), t.radius.chip);
            g.setColour (t.line);
            g.drawRoundedRectangle (band.toFloat().reduced (0.5f), t.radius.chip, 1.0f);
            // 윗줄과 같은 마크 (MainComponent와 같은 색)
            const auto mark = juce::Rectangle<float> (static_cast<float> (band.getX() + 10), static_cast<float> (band.getCentreY() - 13), 26.0f, 26.0f);
            ui::drawAppMark (g, mark, { t.flame, t.ember, t.spark, t.dark ? juce::Colour() : t.on });
        }

        caption (primary, "주요 · 화면에 하나");
        caption (secondary, "보조");
        caption (quiet, "조용한");
        caption (danger, "위험 · 확인 창");
        caption (record, "녹음");
        caption (recordingButton, "녹음 중");
        caption (disabled, "꺼짐");
        caption (toggled, "켜짐(토글)");
        caption (playButton, "아이콘만 · 툴팁");
        caption (autoplay, "나뉜 버튼: 왼쪽 동작, 오른쪽 고르기");
        caption (countIn, "체크 상자");
        caption (portrait, "스위치");
        caption (viewSegments[0], "세그먼트: 고른 칸은 회색");

        g.setColour (t.muted);
        g.setFont (ui::font (ui::type::caption));
        g.drawText (ko ("음량"), 40, 352, 40, ui::size::control, juce::Justification::centredLeft, false);
        g.drawText (ko ("피치"), 40, 390, 40, ui::size::control, juce::Justification::centredLeft, false);
        g.drawText (ko ("꺼짐"), 40, 428, 40, ui::size::control, juce::Justification::centredLeft, false);

        // 아이콘
        {
            constexpr int perRow = 11, cellW = 80, cellH = 56;

            for (int i = 0; i < ui::icons::count; ++i)
            {
                const auto icon = static_cast<ui::Icon> (i);
                const auto cell = juce::Rectangle<int> (40 + (i % perRow) * cellW, 644 + (i / perRow) * cellH, cellW, cellH);
                ui::icons::draw (g, icon, cell.withHeight (26).toFloat().withSizeKeepingCentre (20.0f, 20.0f), t.text);
                g.setColour (t.muted);
                g.setFont (ui::font (ui::type::small));
                g.drawText (ui::icons::name (icon), cell.withTrimmedTop (28).withHeight (16), juce::Justification::centredTop, false);
            }

            // 크기별: 16, 18, 24
            auto x = 40;

            for (const auto side : { 16.0f, 18.0f, 24.0f })
            {
                for (const auto icon : { ui::Icon::play, ui::Icon::metronome, ui::Icon::gear, ui::Icon::warning })
                {
                    ui::icons::draw (g, icon, juce::Rectangle<float> (static_cast<float> (x), 940.0f, side, side), t.quiet);
                    x += juce::roundToInt (side) + 12;
                }

                x += 24;
            }
        }

        // 글자 단계와 색
        {
            struct Step { float size; bool bold; bool number; const char* sample; const char* use; };
            const Step steps[] = {
                { ui::type::display, true, false, "킥", "24 패드 이름" },
                { ui::type::title, true, false, "Big Rusty 24인치", "17 소리 이름" },
                { ui::type::number, true, true, "120 BPM", "16 템포 숫자" },
                { ui::type::section, false, false, "데모 악보 · 연주", "14 탭 · 칸 제목" },
                { ui::type::body, false, false, "자동연주 · 받아 적기", "13 본문 · 버튼" },
                { ui::type::caption, false, false, "120 BPM · 48마디", "12 설명 · 상태 줄" },
                { ui::type::small, false, false, "페달 2 · 인트로", "11 키캡 · 꼬리표" },
            };

            auto y = 640;

            for (const auto& step : steps)
            {
                g.setColour (t.text);
                g.setFont (step.number ? ui::numberFont (step.size, step.bold) : ui::font (step.size, step.bold));
                g.drawText (ko (step.sample), 984, y, 240, 32, juce::Justification::centredLeft, false);
                g.setColour (t.muted);
                g.setFont (ui::font (ui::type::caption));
                g.drawText (ko (step.use), 1230, y, 170, 32, juce::Justification::centredRight, false);
                y += 34;
            }

            const juce::Colour swatches[] = { t.background, t.edge, t.panel, t.stand, t.card, t.field, t.raised, t.select,
                                              t.lineStrong, t.onLine, t.flame, t.ember, t.emberFill, t.spark, t.on, t.good };
            auto x = 984;

            for (const auto colour : swatches)
            {
                const auto swatch = juce::Rectangle<float> (static_cast<float> (x), 892.0f, 22.0f, 22.0f);
                g.setColour (colour);
                g.fillRoundedRectangle (swatch, 5.0f);
                g.setColour (t.lineStrong);
                g.drawRoundedRectangle (swatch.reduced (0.5f), 5.0f, 1.0f);
                x += 26;
            }

            g.setColour (t.muted);
            g.setFont (ui::font (ui::type::small));
            g.drawText (ko ("void edge panel stand card field raised select · lineStrong onLine · flame ember emberFill spark on good"),
                        984, 920, 420, 32, juce::Justification::topLeft, false);
        }
    }

private:
    std::array<juce::TextButton, 7> tabs;
    std::array<ui::StatusLamp, 5> lamps;

    juce::TextButton primary, secondary, quiet, danger, record, recordingButton, disabled, disabledPrimary, toggled;
    ui::IconButton playButton { ui::Icon::play, ko ("재생 (Ctrl+Space)"), ui::ButtonKind::secondary };
    ui::IconButton startButton { ui::Icon::toStart, ko ("처음으로") };
    ui::IconButton gearButton { ui::Icon::gear, ko ("설정") };
    ui::IconButton moreButton { ui::Icon::more, ko ("더 보기") };
    ui::SplitButton autoplay, videoSplit, recordSplit;

    ui::SwitchChip scoreChip, namesChip, loopChip, metronomeOn, metronomeOff;
    juce::ToggleButton countIn, replace, portrait, portraitOff, disabledToggle;
    std::array<juce::TextButton, 2> viewSegments;
    std::array<juce::TextButton, 3> gridSegments;

    juce::Slider volume, pitch, disabledSlider;
    juce::ComboBox combo;
    juce::TextEditor editor;
    ui::NumberField tempo { 30, 300, " BPM" };
    ui::Chip uncertain { ui::Chip::Kind::warning }, overwrite { ui::Chip::Kind::warning }, recordChip { ui::Chip::Kind::neutral },
             neutralChip { ui::Chip::Kind::neutral };

    ui::Toast toastInfo { ko ("킷을 읽지 못해 지금 킷으로 계속합니다"), ui::NoticeKind::warning, ko ("자세히"), [] {} };
    ui::Toast toastWarning { ko ("악보를 만들지 못했습니다"), ui::NoticeKind::warning, {}, {} };
    ui::Toast toastDone { ko ("킷을 내보냈습니다"), ui::NoticeKind::done, ko ("폴더 열기"), [] {} };
    TooltipPicture tooltip { ko ("재생 중에는 손잡이를 끌어 옮김") };

    MenuPicture menuVoices { ko ("자동연주가 칠 악기"),
                             { { ko ("전부"), {}, true, true }, { ko ("발만"), ko ("킥 · 페달") }, { ko ("손만") }, { {}, {}, false, false, true },
                               { ko ("악기 하나씩"), {}, false, false, false, true, true } } };
    MenuPicture menuRecord { ko ("받아 적기 · 이 악보에 더하기"),
                             { { ko ("카운트인"), {}, true }, { ko ("덮어쓰기") }, { {}, {}, false, false, true },
                               { ko ("5마디부터"), ko ("고른 마디") }, { ko ("곡 없는 새 악보"), {}, false, false, false, false } } };
};

} // namespace

std::unique_ptr<juce::Component> makeComponentGallery()
{
    return std::make_unique<Gallery>();
}
