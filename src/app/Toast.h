#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

/** 창 없는 알림(토스트). 윗줄 아래 가운데에 몇 초 떴다가 사라진다. 모달이 아니라 연주와 마우스 드럼을 막지 않는다.

    쓰는 기준: 되돌릴 수 없는 일을 묻는 확인(삭제, 덮어쓰기, 초기화)만 모달 창(ui::confirm)으로 남긴다.
    알리기만 하면 되는 것(만들었습니다, 열지 못했습니다, 내보냈습니다)은 모두 ui::notify로 띄운다.
    긴 설명이나 오류 내용은 [자세히] 같은 동작으로 열어 보게 한다. */
namespace ui
{

enum class NoticeKind
{
    info,       // 중성 테두리, 정보 아이콘
    done,       // 끝난 일 (체크 아이콘)
    warning,    // 불티 테두리, 경고 아이콘 (못 했습니다)
    record      // 불씨 테두리 (녹음 계열)
};

/** 알림을 띄운다. actionText가 있으면 오른쪽에 그 버튼을 달고 누르면 action을 부른다 (예: "자세히", "폴더 열기").
    알림을 받을 곳(ToastHost)이 없으면(창이 뜨기 전, 도구 실행) 모달 창으로 대신 알린다. 화면 스레드에서만 부른다. */
void notify (const juce::String& text, NoticeKind kind = NoticeKind::info,
             const juce::String& actionText = {}, std::function<void()> action = {});

/** 알림을 받을 곳(ToastHost)이 있는지. 없으면 notify는 모달 창으로 알린다. */
bool canNotify();

/** 알림 하나의 그림 (높이 36 알약). ToastHost가 만들고, 부품 모음 화면도 쓴다. */
class Toast final : public juce::Component
{
public:
    Toast (const juce::String& text, NoticeKind kind, const juce::String& actionText, std::function<void()> action);

    int getIdealWidth() const;
    bool hasAction() const noexcept    { return action != nullptr; }

    /** 동작 버튼을 눌러 닫힐 때. */
    std::function<void (Toast&)> onDismiss;

    void paint (juce::Graphics&) override;
    void resized() override;

    juce::String text;
    NoticeKind kind;

private:
    juce::TextButton actionButton;
    std::function<void()> action;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Toast)
};

/** 알림들을 담는 곳. MainComponent가 하나를 갖고 맨 위 자식으로 둔다. 자기 크기는 떠 있는 알림들만큼이고
    (없으면 숨는다) 클릭은 알림의 동작 버튼만 받는다 (알림의 글과 그림자는 아래 부품이 받는다).
    연주 화면의 마우스 자리 목록은 이것을 가린 것으로 치지 않는다 (MouseRouter). */
class ToastHost final : public juce::Component,
                        private juce::Timer
{
public:
    ToastHost();
    ~ToastHost() override;

    /** 알림이 놓일 가운데 위 자리 (윗줄 바로 아래). 부모 좌표. */
    void setAnchor (juce::Point<int> topCentre, int maxWidth);

    void show (const juce::String& text, NoticeKind kind, const juce::String& actionText, std::function<void()> action);
    int getNumShown() const noexcept    { return toasts.size(); }
    juce::String getText (int index) const;

    static constexpr int shownSeconds = 6;
    static constexpr int maxShown = 3;

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    void layout();
    void dismiss (Toast&);

    struct Entry
    {
        std::unique_ptr<Toast> toast;
        juce::uint32 shownAt = 0;
        juce::Image shadow;    // 맨 위 높이의 그림자 그림. 알림의 크기가 바뀔 때만 다시 만든다
    };

    juce::OwnedArray<Entry> toasts;
    juce::Point<int> anchor;
    int maxWidth = 600;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ToastHost)
};

} // namespace ui
