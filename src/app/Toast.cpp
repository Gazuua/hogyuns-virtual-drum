#include "Toast.h"

#include "Icons.h"
#include "LookAndFeel.h"
#include "Text.h"
#include "Theme.h"

namespace ui
{

namespace
{

/** 알림을 받을 곳. 나중에 만든 것이 받는다 (검사는 화면을 여러 번 만든다). */
juce::Array<ToastHost*>& hosts()
{
    static juce::Array<ToastHost*> list;
    return list;
}

constexpr int shadowMargin = 48;    // 맨 위 높이의 그림자(흐림 32, 아래로 14)가 들어갈 둘레
constexpr int gapBetween = 8;
constexpr float fadeSeconds = 0.4f;

} // namespace

bool canNotify()
{
    return ! hosts().isEmpty();
}

void notify (const juce::String& text, NoticeKind kind, const juce::String& actionText, std::function<void()> action)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (! hosts().isEmpty())
    {
        hosts().getLast()->show (text, kind, actionText, std::move (action));
        return;
    }

    // 받을 곳이 없으면(창이 뜨기 전) 모달 창으로 알린다.
    juce::AlertWindow::showMessageBoxAsync (kind == NoticeKind::warning ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon,
                                            text, {}, ko ("확인"));
}

//==============================================================================
Toast::Toast (const juce::String& textToShow, NoticeKind kindToUse, const juce::String& actionText, std::function<void()> actionToRun)
    : text (textToShow), kind (kindToUse), action (std::move (actionToRun))
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);

    // 알림의 글은 누르기를 받지 않는다 (아래의 부품이 그대로 받는다). 동작 버튼만 받는다.
    setInterceptsMouseClicks (false, action != nullptr);

    if (action != nullptr)
    {
        actionButton.setButtonText (actionText.isNotEmpty() ? actionText : ko ("자세히"));
        setButtonKind (actionButton, ButtonKind::quiet);
        actionButton.setWantsKeyboardFocus (false);
        actionButton.setMouseClickGrabsKeyboardFocus (false);
        actionButton.onClick = [this]
        {
            auto run = action;

            if (onDismiss)
                onDismiss (*this);    // this는 여기서 사라질 수 있다

            if (run)
                run();
        };
        addAndMakeVisible (actionButton);
    }
}

int Toast::getIdealWidth() const
{
    auto width = 12 + 16 + 10 + textWidth (font (type::body), text);

    if (action != nullptr)
        width += 10 + idealButtonWidth (actionButton) + 4;
    else
        width += 16;

    return width;
}

void Toast::resized()
{
    if (action != nullptr)
    {
        actionButton.setSize (idealButtonWidth (actionButton), 28);
        actionButton.setTopRightPosition (getWidth() - 4, (getHeight() - 28) / 2);
    }
}

void Toast::paint (juce::Graphics& g)
{
    const auto& t = theme();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = bounds.getHeight() * 0.5f;

    auto outline = t.lineStrong;
    auto iconColour = t.quiet;
    auto icon = Icon::info;

    switch (kind)
    {
        case NoticeKind::info:       break;
        case NoticeKind::done:       icon = Icon::check;   iconColour = t.good; break;
        case NoticeKind::warning:    icon = Icon::warning; iconColour = t.warning; outline = t.spark.withAlpha (t.dark ? 0.45f : 0.9f); break;
        case NoticeKind::record:     icon = Icon::record;  iconColour = t.ember;   outline = t.ember.withAlpha (0.5f); break;
    }

    g.setColour (t.menu);
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (outline);
    g.drawRoundedRectangle (bounds, radius, 1.0f);

    auto area = getLocalBounds().withTrimmedLeft (12);
    icons::draw (g, icon, area.removeFromLeft (16).toFloat().withSizeKeepingCentre (16.0f, 16.0f), iconColour);
    area.removeFromLeft (10);

    if (action != nullptr)
        area.setRight (actionButton.getX() - 6);
    else
        area.removeFromRight (16);

    g.setColour (t.text);
    g.setFont (font (type::body));
    g.drawFittedText (text, area, juce::Justification::centredLeft, 1, 1.0f);
}

//==============================================================================
ToastHost::ToastHost()
{
    setInterceptsMouseClicks (false, true);
    setWantsKeyboardFocus (false);
    setVisible (false);
    hosts().add (this);
}

ToastHost::~ToastHost()
{
    hosts().removeAllInstancesOf (this);
}

void ToastHost::setAnchor (juce::Point<int> topCentre, int widthLimit)
{
    anchor = topCentre;
    maxWidth = juce::jmax (200, widthLimit);
    layout();
}

void ToastHost::show (const juce::String& text, NoticeKind kind, const juce::String& actionText, std::function<void()> action)
{
    // 같은 글이 이미 떠 있으면: 둘 다 동작이 없으면 시간만 늘린다. 동작이 있으면 새것으로 바꾼다
    // (같은 제목의 다른 실패가 오면 [자세히]가 새 내용을 열게).
    for (int i = 0; i < toasts.size(); ++i)
    {
        auto& entry = *toasts[i];

        if (entry.toast->text != text)
            continue;

        if (action == nullptr && ! entry.toast->hasAction())
        {
            entry.shownAt = juce::Time::getMillisecondCounter();
            entry.toast->setAlpha (1.0f);
            return;
        }

        toasts.remove (i);
        break;
    }

    while (toasts.size() >= maxShown)
        toasts.remove (0);

    auto* entry = toasts.add (new Entry());
    entry->toast = std::make_unique<Toast> (text, kind, actionText, std::move (action));
    entry->toast->onDismiss = [this] (Toast& toast) { juce::MessageManager::callAsync ([safe = SafePointer<ToastHost> (this), target = &toast]
    {
        if (safe != nullptr)
            safe->dismiss (*target);
    }); };
    entry->shownAt = juce::Time::getMillisecondCounter();
    addAndMakeVisible (*entry->toast);

    layout();
    startTimerHz (20);
}

juce::String ToastHost::getText (int index) const
{
    if (auto* entry = toasts[index])
        return entry->toast->text;

    return {};
}

void ToastHost::dismiss (Toast& toast)
{
    for (int i = 0; i < toasts.size(); ++i)
    {
        if (toasts[i]->toast.get() == &toast)
        {
            toasts.remove (i);
            break;
        }
    }

    layout();
}

void ToastHost::layout()
{
    if (toasts.isEmpty())
    {
        setVisible (false);
        stopTimer();
        return;
    }

    // 새 알림이 위에 온다. 그림자 자리를 둘레에 둔다.
    auto widest = 0;

    for (auto* entry : toasts)
        widest = juce::jmax (widest, juce::jmin (maxWidth, entry->toast->getIdealWidth()));

    const auto height = toasts.size() * size::toast + (toasts.size() - 1) * gapBetween;
    setBounds (juce::Rectangle<int> (widest + 2 * shadowMargin, height + 2 * shadowMargin)
                   .withPosition (anchor.x - widest / 2 - shadowMargin, anchor.y - shadowMargin + gapBetween));

    auto y = shadowMargin;

    for (int i = toasts.size(); --i >= 0;)
    {
        auto& toast = *toasts[i]->toast;
        const auto width = juce::jmin (maxWidth, toast.getIdealWidth());
        toast.setBounds ((getWidth() - width) / 2, y, width, size::toast);
        y += size::toast + gapBetween;
    }

    setVisible (true);
    toFront (false);
    repaint();
}

void ToastHost::paint (juce::Graphics& g)
{
    // 맨 위 높이의 그림자 (알림마다, 사라지는 동안 함께 옅어진다). 흐림 계산은 무거워 그림으로 만들어 두고 크기가 바뀔 때만 다시 만든다.
    for (auto* entry : toasts)
    {
        const auto& toast = *entry->toast;
        const auto area = toast.getBounds();
        const auto wanted = area.expanded (shadowMargin).withZeroOrigin();

        if (entry->shadow.isNull() || entry->shadow.getBounds() != wanted)
        {
            entry->shadow = juce::Image (juce::Image::ARGB, wanted.getWidth(), wanted.getHeight(), true);
            juce::Graphics shadowGraphics (entry->shadow);
            juce::Path shape;
            shape.addRoundedRectangle (area.withPosition (shadowMargin, shadowMargin).toFloat(), static_cast<float> (area.getHeight()) * 0.5f);
            theme().elevation.top.drawForPath (shadowGraphics, shape);
        }

        g.setOpacity (toast.getAlpha());
        g.drawImageAt (entry->shadow, area.getX() - shadowMargin, area.getY() - shadowMargin);
    }
}

void ToastHost::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    auto changed = false;

    for (int i = toasts.size(); --i >= 0;)
    {
        auto& entry = *toasts[i];

        // 마우스를 올려 둔 동작 알림은 기다린다 (알림의 글은 누르기를 받지 않으므로 자리로 본다).
        if (entry.toast->hasAction() && entry.toast->isShowing()
            && entry.toast->getScreenBounds().contains (juce::Desktop::getMousePosition()))
        {
            entry.shownAt = now;
            entry.toast->setAlpha (1.0f);
            continue;
        }

        const auto age = static_cast<float> (now - entry.shownAt) / 1000.0f;

        if (age >= static_cast<float> (shownSeconds))
        {
            toasts.remove (i);
            changed = true;
        }
        else if (age > static_cast<float> (shownSeconds) - fadeSeconds)
        {
            entry.toast->setAlpha ((static_cast<float> (shownSeconds) - age) / fadeSeconds);
            repaint();
        }
    }

    if (changed)
        layout();
}

} // namespace ui
