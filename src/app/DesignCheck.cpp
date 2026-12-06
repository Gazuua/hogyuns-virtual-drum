// 자체 검사의 한 부분: 무대 2 디자인의 기반(테마 토큰, 글꼴, 아이콘, 버튼 모양, 창 없는 알림, 상태 줄 도구)을 본다.

#include "MainComponent.h"
#include "MouseRouter.h"

#include "core/PadKinds.h"

namespace
{

juce::String hex (juce::Colour colour)
{
    return "#" + colour.toDisplayString (false);
}

} // namespace

bool checkDesign (MainComponent& main, juce::String& report)
{
    report << "\n[design]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 1. 세 테마가 토큰을 모두 갖고(불투명), 글자 대비가 기준을 넘는다.
    for (const auto& id : ui::themeIds())
    {
        const auto t = ui::makeTheme (id);
        const juce::Colour tokens[] = { t.background, t.edge, t.panel, t.stand, t.lip, t.card, t.field, t.raised, t.select, t.segmentTrack,
                                        t.segmentOn, t.well, t.emberFillInk, t.knob, t.menu, t.tip, t.tipLine, t.dialog, t.line, t.lineStrong, t.onLine,
                                        t.text, t.quiet, t.muted, t.faint, t.flame, t.flameShade, t.flameText,
                                        t.ember, t.emberFill, t.emberInk, t.spark, t.dangerFill, t.on, t.onInk, t.switchKnob,
                                        t.disabledFill, t.disabledText, t.warning, t.good, t.info,
                                        t.video.background, t.video.scoreBack, t.video.playhead, t.video.title, t.video.time, t.video.barTrack, t.video.barFill };
        auto opaque = true;

        for (const auto colour : tokens)
            opaque = opaque && colour.isOpaque();

        expect (opaque, id + ": every colour token is set");
        expect (t.surface == t.panel && t.surfaceRaised == t.raised && t.surfaceSunken == t.well && t.accent == t.flame
                    && t.selection == t.select && t.textMuted == t.muted && t.textFaint == t.faint && t.border == t.line,
                id + ": the old token names point at the new ones");
        expect (t.flame == juce::Colour (0xffff8c1a) && t.ember == juce::Colour (0xffff4b3a) && t.spark == juce::Colour (0xffffd43b),
                id + ": the three flame colours are the icon's");

        struct Pair { juce::Colour ink, back; float minimum; const char* what; };
        const Pair pairs[] = {
            { t.text, t.background, 7.0f, "text on the window" },
            { t.text, t.raised, 7.0f, "text on a button" },
            { t.text, t.select, 4.5f, "text on a selected row" },
            { t.quiet, t.background, 4.5f, "quiet text on the window" },
            { t.muted, t.panel, 4.5f, "muted text on a panel" },
            { t.faint, t.panel, 4.5f, "faint text on a panel" },
            { t.faint, t.edge, 4.5f, "faint text on the status bar" },
            { t.flameText, t.flame, 4.5f, "text on the primary button" },
            { t.onInk, t.on, 4.5f, "ink on a switched-on mark" },
            { t.emberInk, t.dangerFill, 4.5f, "danger button text" },
            { t.emberFillInk, t.emberFill, 4.5f, "ink on the recording button" },
            { t.warning, t.background, 4.5f, "warning text on the window" },
            { t.warning, t.panel, 4.5f, "warning text on a panel" },
            { t.text, t.menu, 7.0f, "text in a menu" },
            { t.text, t.tip, 7.0f, "text in a tooltip" },
        };

        juce::StringArray weak;

        for (const auto& pair : pairs)
            if (const auto ratio = ui::contrastRatio (pair.ink, pair.back); ratio < pair.minimum)
                weak.add (juce::String (pair.what) + " " + juce::String (ratio, 2));

        expect (weak.isEmpty(), id + ": text contrast meets 4.5:1 (7:1 for body text)" + (weak.isEmpty() ? juce::String() : " (" + weak.joinIntoString (", ") + ")"));

        // 면의 경계: 오목한 자리(값 타일, 진행 막대, 그래프)는 패널과 면이 다르고 테두리가 보인다.
        // 고른 세그먼트 칸은 묶음 바탕과 뚜렷이 다르다 (light는 흰 알약에 테두리).
        const auto wellOnPanel = ui::contrastRatio (t.well, t.panel), wellLine = ui::contrastRatio (t.line, t.well);
        expect (wellOnPanel >= 1.08f && wellLine >= 1.15f,
                id + ": a sunken well stands apart from its panel (face " + juce::String (wellOnPanel, 2) + ", outline " + juce::String (wellLine, 2) + ")");

        const auto segment = ui::contrastRatio (t.segmentOn, t.segmentTrack);
        expect (segment >= 1.2f && (t.dark || ! t.segmentOnLine.isTransparent()),
                id + ": the chosen segment stands apart from its track (" + juce::String (segment, 2) + ")");
    }

    // 2. 영상 · 드럼 그림 · 악기 · 악보 바탕의 색은 무대 2 전 그대로다 (영상이 바뀌지 않게).
    {
        const auto t = ui::makeTheme ("graphite");
        expect (t.video.background == juce::Colour (0xff1c1c1e) && t.video.scoreBack == juce::Colour (0xff161618)
                    && t.video.playhead == juce::Colour (0xffff9f0a) && t.video.barFill == juce::Colour (0xff64a8ff),
                "graphite video colours are unchanged (" + hex (t.video.background) + ", " + hex (t.video.playhead) + ")");
        expect (t.stage.rugTrim == juce::Colour (0xffff9f0a).withAlpha (0.45f) && t.stage.plankNear == juce::Colour (0xff302a26)
                    && t.stage.nameText == juce::Colour (0xfff5f5f7),
                "graphite drum stage colours are unchanged");
        expect (t.kick == juce::Colour (0xffff6961) && t.snare == juce::Colour (0xffffb340) && t.hihat == juce::Colour (0xff5ac8e0)
                    && t.cymbal == juce::Colour (0xffbf8cf2) && t.stand == juce::Colour (0xff161618),
                "graphite instrument colours and the score background are unchanged");
        expect (ui::makeTheme ("midnight").stage.rugTrim == juce::Colour (0xff7c8cff).withAlpha (0.55f)
                    && ui::makeTheme ("light").video.playhead == juce::Colour (0xff2563eb),
                "midnight and light keep their old stage and video colours");
    }

    // 3. 글꼴: 크기는 em이고(맑은 고딕은 높이가 em의 1.33배쯤), 숫자 칸은 Segoe UI, 넘치는 글은 누르지 않는다.
    {
        const auto body = ui::font (ui::type::body);
        expect (body.getHeight() > ui::type::body * 1.2f && body.getHeight() < ui::type::body * 1.5f,
                "ui::font sizes are em pixels (13px body is " + juce::String (body.getHeight(), 1) + "px tall)");
        expect (ui::numberFont (ui::type::number).getTypefaceName() == "Segoe UI", "number fields use Segoe UI");
        expect (ui::font (1.0f).getHeight() >= ui::type::minimum, "no text smaller than 11px");

        juce::Label label;
        juce::Component parent;
        ui::setupLabel (parent, label, ko ("가"), ui::Text::caption);
        expect (label.getMinimumHorizontalScale() == 1.0f, "labels shorten long text instead of squeezing it");

        // 여러 줄 글은 띄어쓰기에서만 나눈다: 한 낱말은 좁아도 끊지 않고(그릴 때 끝을 줄인다), 두 낱말은 두 줄.
        const auto caption = ui::font (ui::type::caption);
        const auto oneWord = ui::wrapText (ko ("사이드스틱"), caption, 20, 2);
        const auto twoWords = ui::wrapText (ko ("하이햇 스플래시"), caption, ui::textWidth (caption, ko ("스플래시")) + 2, 2);
        expect (oneWord.size() == 1 && oneWord[0] == ko ("사이드스틱") && twoWords.size() == 2 && twoWords[1] == ko ("스플래시"),
                "text blocks break lines only between words (" + oneWord.joinIntoString ("/") + ", " + twoWords.joinIntoString ("/") + ")");
    }

    // 4. 아이콘: 모두 모양이 있고 24 격자 안에 그린다.
    {
        auto all = true;
        juce::StringArray bad;

        for (int i = 0; i < ui::icons::count; ++i)
        {
            const auto icon = static_cast<ui::Icon> (i);
            const auto bounds = ui::icons::outline (icon, 24.0f).getBounds();

            if (bounds.isEmpty() || bounds.getX() < -1.5f || bounds.getY() < -1.5f || bounds.getRight() > 25.5f || bounds.getBottom() > 25.5f)
            {
                all = false;
                bad.add (ui::icons::name (icon));
            }
        }

        expect (all, juce::String (ui::icons::count) + " icons draw inside the 24 grid" + (bad.isEmpty() ? juce::String() : " (" + bad.joinIntoString (", ") + ")"));
    }

    // 5. 버튼: 쓸 수 없는 것은 알파를 곱하지 않고 정해진 색으로, 녹음 계열은 위험과 다른 모양으로 그린다.
    {
        const auto& t = ui::theme();

        const auto fillOf = [] (juce::TextButton& button)
        {
            button.setSize (80, ui::size::control);
            const auto image = button.createComponentSnapshot (button.getLocalBounds(), true, 1.0f);
            return image.getPixelAt (6, ui::size::control / 2);
        };

        juce::TextButton disabled ("x");
        ui::setButtonKind (disabled, ui::ButtonKind::primary);
        disabled.setEnabled (false);
        expect (fillOf (disabled) == t.disabledFill, "a disabled primary button is the fixed disabled colour");

        juce::TextButton recordButton ("x"), dangerButton ("x");
        ui::setButtonKind (recordButton, ui::ButtonKind::record);
        ui::setButtonKind (dangerButton, ui::ButtonKind::danger);
        expect (fillOf (recordButton) == t.raised && fillOf (dangerButton) == t.dangerFill, "record and danger buttons look different");

        recordButton.setToggleState (true, juce::dontSendNotification);
        expect (fillOf (recordButton) == t.emberFill, "a switched-on record button fills with ember (recording)");

        const auto confirm = ui::makeConfirmWindow (nullptr, ko ("패드 삭제"), ko ("검사"), ko ("삭제"), true);
        expect (ui::getButtonKind (*confirm->getButton (0)) == ui::ButtonKind::destroy, "a dangerous confirm's action button is the destroy kind");

        juce::TextButton withIcon (ko ("복제"));
        juce::TextButton plain (ko ("복제"));
        ui::setButtonIcon (withIcon, ui::Icon::copy);
        withIcon.setSize (10, ui::size::control);
        plain.setSize (10, ui::size::control);
        expect (ui::idealButtonWidth (withIcon) == ui::idealButtonWidth (plain) + ui::size::icon + 6, "an icon adds its width to a button");

        ui::SplitButton split;
        split.setText (ko ("자동연주"));
        split.setMenuText (ko ("악기"), ko ("전부"));
        expect (split.getIdealWidth() > ui::idealButtonWidth (split.getMainButton()) + 40 && ! split.getMainButton().getWantsKeyboardFocus(),
                "a split button has a menu part and takes no keyboard focus");

        ui::SwitchChip chip (ko ("악보"));
        expect (! chip.getWantsKeyboardFocus() && ui::getToggleStyle (chip) == ui::ToggleStyle::chip, "a switch chip takes no keyboard focus");
    }

    // 6. 창 없는 알림: 윗줄 아래에 뜨고, 모달이 아니며, 연주 화면의 마우스 자리를 줄이지 않는다.
    {
        main.showPage (MainComponent::pageIndexFromName ("play"));
        auto& play = main.getPage (MainComponent::pageIndexFromName ("play"));
        const auto before = MouseRouter::visibleScreenArea (play);
        const auto shownBefore = main.getToastHost().getNumShown();

        ui::notify (ko ("검사 알림"), ui::NoticeKind::warning, ko ("자세히"), [] {});
        const auto& host = main.getToastHost();
        auto clicksSelf = true, clicksChildren = false;
        host.getInterceptsMouseClicks (clicksSelf, clicksChildren);

        expect (host.getNumShown() == shownBefore + 1 && host.isVisible() && juce::Component::getCurrentlyModalComponent() == nullptr,
                "ui::notify shows a toast without a modal window");
        expect (host.getY() < ui::size::header + 40 && std::abs (host.getBounds().getCentreX() - main.getWidth() / 2) <= 1,
                "the toast sits just below the header, in the middle");
        expect (! clicksSelf && MouseRouter::visibleScreenArea (play) == before, "the toast does not take the mouse drum's place");

        // 짧은 내용은 알림 글에 함께, 긴 내용은 [자세히] 뒤에. 종류는 부르는 쪽이 정한다.
        ui::showMessage (ko ("검사를 못 했습니다"), ko ("짧은 까닭."), ui::NoticeKind::warning);
        const auto shortShown = host.getText (host.getNumShown() - 1);
        ui::showMessage (ko ("검사 결과"), juce::String::repeatedString (ko ("긴 내용 "), 20), ui::NoticeKind::info);
        expect (host.getNumShown() == juce::jmin (ui::ToastHost::maxShown, shownBefore + 3) && juce::Component::getCurrentlyModalComponent() == nullptr
                    && shortShown == ko ("검사를 못 했습니다 · 짧은 까닭") && host.getText (host.getNumShown() - 1) == ko ("검사 결과"),
                "ui::showMessage is a toast too: short details in its text, long ones behind its button");
    }

    // 7. 상태 줄 도구와 상태 등 자리
    {
        expect (main.getAppMarkArea().getWidth() == ui::size::appMark && main.getAppMarkArea().getY() >= 0,
                "the header keeps a 28px place for the app mark");

        ui::StatusLamp::State state;
        state.kind = ui::StatusLamp::Kind::record;
        state.text = ko ("받아 적는 중");
        state.tail = ko ("37타");
        main.getStatusLamp().setState (state);
        main.resized();
        expect (main.getStatusLamp().isVisible() && main.getStatusLamp().getWidth() > 100 && main.getStatusLamp().getY() < ui::size::header,
                "the status lamp shows in the middle of the header when something runs");
        main.getStatusLamp().clear();
        main.resized();
        expect (! main.getStatusLamp().isVisible(), "and hides when nothing runs");
    }

    return ok;
}
