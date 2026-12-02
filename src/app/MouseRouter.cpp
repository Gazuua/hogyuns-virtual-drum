#include "MouseRouter.h"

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
    if (! shown.isShowing() || session.hasGivenUpMouseTakeover())
        return nullptr;

    const auto visible = visibleScreenArea (shown);

    if (visible.isEmpty() || isCoveredByOtherWindow (shown, visible))
        return nullptr;

    auto targets = std::make_shared<hvd::MouseTargets>();
    const auto frame = juce::Desktop::getInstance().getDisplays().logicalToPhysical (visible.toFloat());
    targets->left = frame.getX();
    targets->top = frame.getY();
    targets->right = frame.getRight();
    targets->bottom = frame.getBottom();
    return targets;
}

hvd::MouseTarget MouseRouter::makeTarget (const juce::Component& component, juce::Rectangle<float> area, hvd::MouseTarget::Shape shape,
                                          int pad, int spot)
{
    // 입력 스레드는 모니터의 실제 화소로 커서 자리를 받는다.
    const auto bounds = juce::Desktop::getInstance().getDisplays().logicalToPhysical (component.localAreaToGlobal (area));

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

    session.giveUpMouseTakeover();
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

            // 툴팁은 마우스가 다가가면 숨는다.
            if (! cover->isVisible() || ! (clicksSelf || clicksChildren) || dynamic_cast<const juce::TooltipWindow*> (cover) != nullptr)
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
