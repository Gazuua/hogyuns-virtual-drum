#include "MouseRouter.h"

#include "Toast.h"

namespace
{

/** 창 하나의 자리를 모니터의 실제 화소로 바꾸는 값. 창 전체는 창의 배율 하나로 그려진다. 배율이 다른 모니터에
    걸쳐도 그렇다 (JUCE HWNDComponentPeer::localToMultimonitor와 같은 셈). JUCE의 Displays::logicalToPhysical은
    넓이가 가장 많이 겹친 모니터의 배율을 써서, 다른 배율의 모니터로 넘어간 부분의 자리는 크기가 어긋난다. */
struct WindowTransform
{
    void* window = nullptr;
    juce::Point<float> origin;    // 창의 클라이언트 영역 왼쪽 위 (모니터의 실제 화소)
    float scale = 1.0f;           // 창의 배율 (DPI / 96)
    bool valid = false;

    /** 창(피어 부품) 안의 논리 좌표 → 실제 화소. */
    juce::Rectangle<float> toPhysical (juce::Rectangle<float> inWindow) const    { return inWindow * scale + origin; }
};

/** component가 든 창의 값. 마지막으로 구한 창이면 그 값을 쓴다 (화면 스레드만). fresh면 새로 구한다. */
const WindowTransform& transformFor (const juce::Component& component, bool fresh)
{
    static WindowTransform cached;
    static const WindowTransform none;
    auto* peer = component.getPeer();

    if (peer == nullptr)
        return none;

    if (fresh || ! cached.valid || cached.window != peer->getNativeHandle())
    {
        int x = 0, y = 0;
        double scale = 1.0;

        cached = {};
        cached.window = peer->getNativeHandle();
        cached.valid = hvd::RawKeyboard::clientOriginOf (cached.window, x, y, scale);
        cached.origin = { static_cast<float> (x), static_cast<float> (y) };
        cached.scale = static_cast<float> (scale);
    }

    return cached;
}

/** component 안의 area를 실제 화소로. 창 안의 자리는 부품 사이의 셈으로만 구한다 (화면 좌표를 거치면 모니터마다 배율이 달라진다). */
juce::Rectangle<float> physicalArea (const juce::Component& component, juce::Rectangle<float> area, const WindowTransform& transform)
{
    if (! transform.valid)
        return juce::Desktop::getInstance().getDisplays().logicalToPhysical (component.localAreaToGlobal (area));

    return transform.toPhysical (component.getPeer()->getComponent().getLocalArea (&component, area));
}

/** 화면 좌표의 사각형을 실제 화소로. 두 모서리를 따로 창 안의 자리로 되돌린 뒤 바꾼다 (JUCE는 점마다 그 점의 모니터 배율로 셌다). */
juce::Rectangle<float> physicalScreenArea (const juce::Component& component, juce::Rectangle<float> screenArea, const WindowTransform& transform)
{
    if (! transform.valid)
        return juce::Desktop::getInstance().getDisplays().logicalToPhysical (screenArea);

    const auto& window = component.getPeer()->getComponent();
    const auto topLeft = window.getLocalPoint (nullptr, screenArea.getTopLeft());
    const auto bottomRight = window.getLocalPoint (nullptr, screenArea.getBottomRight());
    return transform.toPhysical (juce::Rectangle<float>::leftTopRightBottom (topLeft.x, topLeft.y, bottomRight.x, bottomRight.y));
}

/** 화면 배치(모니터들과 창의 배율)를 나타내는 값. 바뀌면 다른 값이 된다. 0은 쓰지 않는다. */
std::int64_t layoutOf (const WindowTransform& transform)
{
    juce::String text;
    text << transform.scale;

    for (const auto& display : juce::Desktop::getInstance().getDisplays().displays)
        text << "|" << display.logicalBounds.toString() << "@" << display.scale;

    const auto hash = text.hashCode64();
    return hash != 0 ? hash : 1;
}

} // namespace

MouseRouter::MouseRouter (Session& sessionToUse, std::function<void (const Click&)> playClickToUse)
    : session (sessionToUse),
      playClick (std::move (playClickToUse))
{
}

MouseRouter::~MouseRouter()
{
    if (published != nullptr)
        session.setMouseTargets (nullptr);
}

std::shared_ptr<hvd::MouseTargets> MouseRouter::begin (const juce::Component& shown) const
{
    // 창이 최소화되면 isShowing()이 false다. 우리 팝업이나 대화 상자가 떠 있으면 그 창의 클릭이므로 받지 않는다.
    // 입력 스레드는 창 위에 무엇이 있는지 묻지 않는다.
    if (! shown.isShowing())
        return nullptr;

    // 창의 자리와 배율은 목록을 만들 때마다 새로 구한다. 아래 makeTarget들이 이 값을 쓴다.
    const auto& transform = transformFor (shown, true);
    layout = layoutOf (transform);

    // 맡기기를 그만둔 뒤 모니터나 창의 배율이 바뀌었으면 다시 맡겨 본다.
    if (session.hasGivenUpMouseTakeover())
        session.retryMouseTakeover (layout);

    if (session.hasGivenUpMouseTakeover())
        return nullptr;

    const auto visible = visibleScreenArea (shown);

    if (visible.isEmpty() || isCoveredByOtherWindow (shown, visible))
        return nullptr;

    auto targets = std::make_shared<hvd::MouseTargets>();
    const auto frame = physicalScreenArea (shown, visible.toFloat(), transform);
    targets->left = frame.getX();
    targets->top = frame.getY();
    targets->right = frame.getRight();
    targets->bottom = frame.getBottom();
    return targets;
}

hvd::MouseTarget MouseRouter::makeTarget (const juce::Component& component, juce::Rectangle<float> area, hvd::MouseTarget::Shape shape,
                                          int pad, int spot)
{
    // 입력 스레드는 모니터의 실제 화소로 커서 자리를 받는다. 창의 배율 하나로 바꾼다 (begin이 구해 둔 값).
    const auto bounds = physicalArea (component, area, transformFor (component, false));

    hvd::MouseTarget target;
    target.shape = shape;
    target.left = bounds.getX();
    target.top = bounds.getY();
    target.right = bounds.getRight();
    target.bottom = bounds.getBottom();
    target.pad = static_cast<std::uint16_t> (pad);
    target.spot = spot;
    return target;
}

void MouseRouter::publish (std::shared_ptr<hvd::MouseTargets> targets)
{
    // 바뀌었을 때만 넘긴다.
    const auto same = targets == nullptr ? published == nullptr
                                         : published != nullptr && *published == *targets;

    if (! same)
    {
        published = std::move (targets);
        session.setMouseTargets (published);
    }
}

void MouseRouter::handleClick (int view, int spot, bool right)
{
    // 화면 스레드가 바빴으면 클릭을 늦게 받는다. 누른 때는 지금 처리하는 마우스 메시지가 생긴 시각으로 어림한다.
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const Click click { view, spot, right, now, now - hvd::RawKeyboard::currentMessageAgeMs() };
    collectRawClicks();

    if (! session.isMouseTakenByInput())
    {
        // 맡기기를 막 그만뒀으면 입력 스레드가 이미 친 클릭의 메시지가 늦게 올 수 있다. 그것은 다시 치지 않는다.
        if (! matcher.takePlayed (click))
            playClick (click);

        return;
    }

    matcher.addUi (click);
    reconcile();
}

void MouseRouter::collectRawClicks()
{
    Session::RawClick raw;

    while (session.popRawClick (raw))
        matcher.addRaw (raw);
}

void MouseRouter::reconcile()
{
    // 화면 스레드로 온 클릭마다 입력 스레드가 같은 단추로 친 기록을 찾는다. 입력 스레드는 먼저 받으므로 기록이 먼저 와 있다.
    // 기록이 없으면 여기서 대신 치고, 놓치거나 다른 자리를 친 일이 이어지면(화면 배율 계산이 어긋난 경우 등) 맡기기를 그만둔다.
    collectRawClicks();

    if (! matcher.reconcile (juce::Time::getMillisecondCounterHiRes(), playClick))
        return;

    session.giveUpMouseTakeover (layout);
    published = nullptr;

    // 기록은 남겨 둔다. 이미 친 클릭의 메시지가 늦게 오면 handleClick이 걸러 낸다.
    for (const auto& click : matcher.flush())
        playClick (click);
}

void MouseRouter::release()
{
    published = nullptr;
    session.setMouseTargets (nullptr);
    collectRawClicks();

    for (const auto& click : matcher.flush())
        playClick (click);

    matcher.clear();
}

bool MouseRouter::isCoveredByOtherWindow (const juce::Component& owner, juce::Rectangle<int> area)
{
    // 모달 창(대화 상자, 팝업 메뉴)이 떠 있으면 그 창 밖을 눌러도 화면은 클릭을 받지 않는다.
    if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0)
        return true;

    const auto* own = owner.getTopLevelComponent();
    const auto& desktop = juce::Desktop::getInstance();

    for (int i = 0; i < desktop.getNumComponents(); ++i)
    {
        const auto* other = desktop.getComponent (i);

        if (other == nullptr || other == own || ! other->isVisible())
            continue;

        // 툴팁처럼 클릭을 받지 않는 창은 클릭이 아래로 지나간다.
        if (const auto* peer = other->getPeer(); peer != nullptr && (peer->getStyleFlags() & juce::ComponentPeer::windowIgnoresMouseClicks) != 0)
            continue;

        if (other->getScreenBounds().intersects (area))
            return true;
    }

    return false;
}

juce::Rectangle<int> MouseRouter::visibleScreenArea (const juce::Component& component)
{
    auto area = component.getScreenBounds();

    for (const auto* child = &component; const auto* parent = child->getParentComponent(); child = parent)
    {
        area = area.getIntersection (parent->getScreenBounds());

        // 같은 창에서 위에 겹친 부품(펼친 문제 띠 등)이 가린 부분. 클릭은 그 부품이 받는다.
        for (int i = parent->getIndexOfChildComponent (child) + 1; i < parent->getNumChildComponents(); ++i)
        {
            const auto* cover = parent->getChildComponent (i);
            auto clicksSelf = false, clicksChildren = false;
            cover->getInterceptsMouseClicks (clicksSelf, clicksChildren);

            // 툴팁은 마우스가 다가가면 숨는다. 창 없는 알림(ui::notify)은 윗줄 아래에 잠깐 뜨고 드럼을 막지 않는다:
            // 입력 스레드는 그 자리의 패드도 그대로 친다 (알림의 [자세히]를 패드 위에서 누르면 패드도 울린다).
            if (! cover->isVisible() || ! (clicksSelf || clicksChildren) || dynamic_cast<const juce::TooltipWindow*> (cover) != nullptr
                || dynamic_cast<const ui::ToastHost*> (cover) != nullptr)
                continue;

            area = withoutCover (area, cover->getScreenBounds());
        }
    }

    return area;
}

juce::Rectangle<int> MouseRouter::withoutCover (juce::Rectangle<int> area, juce::Rectangle<int> cover)
{
    // 자리 목록의 테두리는 사각형 하나라 구멍을 낼 수 없다. 가장자리를 통째로 덮은 것만 잘라 내고, 가운데를 덮으면 빈 사각형을 준다.
    const auto overlap = area.getIntersection (cover);

    if (overlap.isEmpty())
        return area;

    if (overlap.getX() == area.getX() && overlap.getRight() == area.getRight())
    {
        if (overlap.getY() == area.getY())
            return area.withTop (overlap.getBottom());

        if (overlap.getBottom() == area.getBottom())
            return area.withBottom (overlap.getY());
    }

    if (overlap.getY() == area.getY() && overlap.getBottom() == area.getBottom())
    {
        if (overlap.getX() == area.getX())
            return area.withLeft (overlap.getRight());

        if (overlap.getRight() == area.getRight())
            return area.withRight (overlap.getX());
    }

    return {};
}
