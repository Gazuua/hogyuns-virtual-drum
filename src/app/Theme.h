#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>

namespace hvd { enum class Instrument : std::uint8_t; }    // core/PadKinds.h

/** 화면 디자인의 기준값(테마 토큰): 색, 모서리, 높이, 그림자, 글자.
    화면과 그림은 색을 직접 적지 않고 ui::theme()에서 읽는다. 테마는 프로그램을 켤 때 한 번 고른다.

    무대 2 (2026-12-06): 어두운 무대에서 드럼이 주인공이고, 조명색은 앱 아이콘의 불꽃 세 색만 쓴다.
    불빛(flame)은 '지금'과 주요 버튼 하나, 불씨(ember)는 녹음 계열, 불티(spark)는 주의.
    켜짐 · 고름 · 채움은 중성 흰색(on)과 회색(select)이다. */
namespace ui
{

/** 지금 화면을 알리는 탭의 모양. 무대 2는 세 테마 모두 밑줄이다. */
enum class TabStyle
{
    underline,    // 글자 아래 불빛 줄
    segment       // 알약 모양 묶음 안에서 고른 칸을 채움 (옛 모양)
};

struct Theme
{
    juce::String id;
    bool dark = true;

    //==============================================================================
    // 면: 어두운 것부터. 명세의 void는 C++ 예약어라 background라 부른다.
    juce::Colour background;        // void: 창 바탕과 무대
    juce::Colour edge;              // 윗줄, 반주 줄, 상태 줄
    juce::Colour panel;             // 큰 칸 (킷 목록, 오른쪽 칸)
    juce::Colour stand;             // 보면대(악보 바탕). 무대 2 전의 악보 바탕과 같다
    juce::Colour lip;               // 보면대 아래 턱
    juce::Colour card;              // 칸 안의 카드 (소리, 조절, 샘플)
    juce::Colour field;             // 값 상자, 템포 칸, 콤보, 글 입력 칸, 상태 등
    juce::Colour raised;            // 보조 버튼, 녹음 버튼
    juce::Colour select;            // 고른 목록 줄, 메뉴 올림, 켜진 버튼
    juce::Colour segmentTrack;      // 세그먼트 묶음의 바탕
    juce::Colour segmentOn;         // 고른 세그먼트 칸 (어두운 테마는 select, light는 흰 알약)
    juce::Colour segmentOnLine;     // 고른 세그먼트 칸의 테두리 (어두운 테마는 투명)
    juce::Colour well;              // 오목한 자리: 진행 막대, 그래프, 값 타일의 바탕. 둘레에 line 테두리를 두른다

    // 떠 있는 것
    juce::Colour menu;              // 팝업 메뉴, 작은 창(CallOutBox), 창 없는 알림
    juce::Colour tip;               // 툴팁
    juce::Colour tipLine;           // 툴팁 테두리
    juce::Colour dialog;            // 확인 창

    // 선
    juce::Colour line;              // 나누는 선, 칸 테두리
    juce::Colour lineStrong;        // 칩 · 메뉴 테두리, 꺼진 스위치 홈
    juce::Colour onLine;            // 켜진 칩 테두리, 편집 중인 칸 테두리, 글 입력 칸의 포커스

    //==============================================================================
    // 글자
    juce::Colour text;              // 본문
    juce::Colour quiet;             // 조용한 버튼 글자, 꺼진 스위치 옆 글자
    juce::Colour muted;             // 설명, 항목 이름, 시간
    juce::Colour faint;             // 상태 줄, 꺼진 버튼 글자. raised 위에는 쓰지 않는다

    //==============================================================================
    // 불꽃 세 색 (아이콘과 같다)
    juce::Colour flame;             // 불빛: 고른 탭 밑줄, 재생선, 지금 박, 지금 줄, 주요 버튼 하나
    juce::Colour flameShade;        // 앱 마크의 불꽃 그늘 면에만
    juce::Colour flameText;         // 불빛 위 글자
    juce::Colour ember;             // 불씨: 받아 적기 · 녹음 점, 녹음 계열 상태 등
    juce::Colour emberFill;         // [마치기], 녹음 중 버튼, 확인 창의 위험 동작
    juce::Colour emberFillInk;      // emberFill 위의 글자와 아이콘
    juce::Colour emberInk;          // 위험 버튼 글자, 녹음 상태 등 글자
    juce::Colour spark;             // 불티: 애매한 음표 칩 · 고리, 알림 테두리 (채움과 테두리)
    juce::Colour dangerFill;        // 위험 버튼 바탕 (어두운 빨강)

    // 켜짐
    juce::Colour on;                // 스위치 홈, 체크, 재생 버튼, 고른 마디 선
    juce::Colour onInk;             // on 위의 글자와 아이콘
    juce::Colour switchKnob;        // 꺼진 스위치의 손잡이
    juce::Colour knob;              // 슬라이더 손잡이

    // 쓸 수 없는 것 (알파를 곱하지 않고 이 색으로 그린다)
    juce::Colour disabledFill;
    juce::Colour disabledText;

    //==============================================================================
    // 옛 이름. 새 토큰을 가리킨다 (link()가 채운다). 새 코드는 위 이름을 쓴다.
    juce::Colour surface;           // = panel
    juce::Colour surfaceRaised;     // = raised
    juce::Colour surfaceSunken;     // = well (진행 막대, 그래프 바탕). 악보 바탕은 stand를 바로 쓴다
    juce::Colour track;             // = select: 슬라이더와 진행 막대의 홈
    juce::Colour border;            // = line
    juce::Colour controlOutline;    // 조절 부품의 테두리. 어두운 테마는 투명
    juce::Colour selection;         // = select
    juce::Colour textMuted;         // = muted
    juce::Colour textFaint;         // = faint
    juce::Colour accent;            // = flame
    juce::Colour accentText;        // = flameText
    juce::Colour danger;            // = ember: 녹음 중, 뮤트, 실패
    juce::Colour warning;           // 경고 글자. 어두운 테마는 spark, 밝은 테마는 읽히게 어둡게
    juce::Colour tabTrack;          // = segmentTrack
    juce::Colour tabSelectedFill;   // = select
    juce::Colour tabSelectedText;   // = text

    //==============================================================================
    juce::Colour hover;             // 마우스를 올렸을 때 덧칠(반투명)
    juce::Colour pressed;           // 눌렀을 때 덧칠(반투명)
    juce::Colour shadow;            // 그림자 색 (elevation의 색과 같다)
    juce::Colour good;              // 맞음, 정상 (박자 기록)
    juce::Colour info;              // 자료 점, 진행한 부분 (연습 기록)

    //==============================================================================
    // 악기 색 (instrumentColour가 고른다). 무대 2에서도 그대로다.
    juce::Colour kick, snare, hihat, tom, ride, cymbal, otherPad;

    //==============================================================================
    // 드럼 그림의 무대. 북과 심벌의 색은 테마와 상관없이 그대로다. 영상도 이 색으로 그린다 (바꾸지 않는다).
    struct Stage
    {
        juce::Colour floor;                     // 널 사이 틈
        juce::Colour plankFar, plankNear;       // 나무 바닥 (먼 쪽, 가까운 쪽)
        juce::Colour plankLine;                 // 널 이음매
        juce::Colour rugFar, rugNear;           // 러그
        juce::Colour rugTrim;                   // 러그 테두리 무늬
        juce::Colour rugShadow;
        juce::Colour light, vignette;           // 가운데 조명, 가장자리 그늘
        juce::Colour nameText, nameHalo;        // 바닥 위에 적는 이름
        juce::Colour keycap, keycapEdge, keycapText;
    } stage;

    /** 영상(VideoExport)의 바탕 · 아래 줄 · 재생선 색. 무대 2 전의 값 그대로 둬서 영상이 바뀌지 않게 한다. */
    struct Video
    {
        juce::Colour background;    // 화면 바탕과 드럼 그림의 둥근 모서리 바깥
        juce::Colour scoreBack;     // 악보 칸
        juce::Colour playhead;      // 악보 재생선
        juce::Colour title, time;   // 아래 줄의 곡 이름, 시간
        juce::Colour barTrack, barFill;
    } video;

    //==============================================================================
    // 모양
    struct Radius
    {
        float control = 6.0f;      // 버튼, 값 상자
        float chip = 8.0f;         // 칩, 세그먼트, 템포 칸, 끌어 놓는 자리
        float card = 10.0f;        // 카드, 메뉴, 작은 창
        float panel = 12.0f;       // 큰 칸, 보면대, 확인 창
        float lamp = 15.0f;        // 상태 등 (높이 30 알약)
        float round = 18.0f;       // 재생 버튼(36 원), 창 없는 알림(높이 36 알약)
    } radius;

    float controlRadius = 6.0f;     // = radius.control (옛 이름)
    float panelRadius = 12.0f;      // = radius.panel (옛 이름)
    TabStyle tabs = TabStyle::underline;

    /** 높낮이 셋: 평평(그림자 없음), 떠 있음(보면대), 맨 위(메뉴 · 툴팁 · 확인 창 · 작은 창 · 알림). 글로우와 흐림은 없다. */
    struct Elevation
    {
        juce::DropShadow floating;
        juce::DropShadow top;
    } elevation;

    /** 악기 색을 칸 바탕으로 쓸 때의 옅은 색. 그 위에는 text 색 글자가 읽힌다. */
    juce::Colour padTint (juce::Colour padColour) const;

    /** fill 위에 올릴 글자색 (밝은 바탕이면 어두운 글자). */
    juce::Colour textOn (juce::Colour fill) const;

    /** 옛 이름(surface, accent 등)을 새 토큰으로 잇는다. 테마를 만들 때 한 번 부른다. */
    void link();
};

/** 지금 테마. */
const Theme& theme();

/** 테마를 고른다. 모르는 이름이면 기본 테마. 화면을 만들기 전에 부른다. */
void setTheme (const juce::String& id);

/** 그 이름의 테마를 만들어 준다 (지금 테마는 그대로다). 모르는 이름이면 기본 테마.
    화면과 다른 색으로 그릴 때 쓴다: 종이 악보는 밝은 테마의 악기 색으로 그린다. */
Theme makeTheme (const juce::String& id);

/** 고를 수 있는 테마 이름(id)과 화면에 보일 이름. */
juce::StringArray themeIds();
juce::String themeDisplayName (const juce::String& id);

inline constexpr const char* defaultThemeId = "graphite";

/** 두 색의 명도 대비 (WCAG, 1 ~ 21). 반투명 색은 받지 않는다. */
float contrastRatio (juce::Colour a, juce::Colour b);

//==============================================================================
/** 간격: 8px 격자. 붙어 있는 부품 사이에만 반 칸(4)을 쓴다. */
namespace space
{
    inline constexpr int tight = 4;      // 한 묶음 안의 부품 사이
    inline constexpr int small = 8;      // 부품 사이
    inline constexpr int medium = 12;    // 줄 사이
    inline constexpr int large = 16;     // 칸 안쪽 여백, 묶음 사이
    inline constexpr int xlarge = 24;    // 큰 묶음 사이

    inline constexpr int control = 30;   // 버튼과 콤보의 높이 (= size::control)
}

/** 높이와 크기. */
namespace size
{
    inline constexpr int control = 30;        // 버튼, 콤보, 값 상자, 칩의 기본 높이
    inline constexpr int compact = 26;        // 상태 줄 안, 좁은 곳
    inline constexpr int large = 56;          // 소리 넘기기, 큰 콤보

    inline constexpr int header = 48;         // 윗줄 띠
    inline constexpr int transport = 56;      // 반주 줄 띠
    inline constexpr int status = 32;         // 상태 줄 띠
    inline constexpr int standHeader = 44;    // 보면대 머리줄 (1120에서 40)
    inline constexpr int lip = 7;             // 보면대 아래 턱

    inline constexpr int appMark = 28;        // 윗줄 왼쪽 앱 마크 자리
    inline constexpr int lamp = 30;           // 상태 등 높이
    inline constexpr int toast = 36;          // 창 없는 알림 높이
    inline constexpr int playButton = 36;     // 재생 버튼 (원)

    inline constexpr int icon = 16;           // 버튼 안의 아이콘
    inline constexpr int iconLarge = 18;      // 아이콘만 있는 버튼의 아이콘
    inline constexpr int switchWidth = 26;    // 스위치
    inline constexpr int switchHeight = 14;
    inline constexpr int checkBox = 18;       // 체크 상자
}

/** 글자 크기 단계 (em px, 웹 글자 크기와 같다). 일곱 단계이고 11px 아래는 쓰지 않는다.
    악보 · 드럼 그림 · 영상 · 종이 악보 안의 글자는 그림에 맞춰 fontOfHeight로 정한다(이 규칙 밖). */
namespace type
{
    inline constexpr float display = 24.0f;    // 굵게: 패드 이름, 연습 기록의 큰 값
    inline constexpr float title = 17.0f;      // 굵게: 소리 이름, 화면 제목
    inline constexpr float number = 16.0f;     // 굵게, 숫자 글꼴: 템포 숫자
    inline constexpr float section = 14.0f;    // 윗줄 탭(지금 탭만 굵게), 칸 제목, 보면대 제목
    inline constexpr float heading = 13.0f;    // 굵게: 칸 안의 작은 제목
    inline constexpr float body = 13.0f;       // 본문, 버튼
    inline constexpr float caption = 12.0f;    // 설명, 항목 이름, 상태 줄, 툴팁
    inline constexpr float small = 11.0f;      // 키캡, 작은 꼬리표 (가장 작은 크기)

    inline constexpr float minimum = small;
}

/** 글 꼬리표의 쓰임. 크기, 굵기, 색이 정해진다. */
enum class Text
{
    title,      // 화면 제목
    section,    // 칸 제목
    heading,    // 칸 안의 작은 제목
    body,       // 본문
    detail,     // 작은 본문 (목록, 파일 이름)
    caption,    // 항목 이름, 설명
    hint,       // 화면 설명 (본문 크기, 옅은 색)
    small,      // 작은 꼬리표
    warning,    // 경고
    number      // 큰 숫자 칸 (템포)
};

//==============================================================================
// 글꼴: 만드는 곳은 여기 하나다. 맑은 고딕 보통 · 굵게, 숫자 칸은 Segoe UI(숫자 폭이 같다). 실행 파일에 글꼴을 넣지 않는다.

/** 맑은 고딕. px는 em 크기(type:: 단계). */
juce::Font font (float px, bool bold = false);

/** 숫자 칸(템포, 시간, 값 상자, 마디 수, 지연)의 글꼴: Segoe UI. 한글이 섞이면 대체 글꼴로 그린다. */
juce::Font numberFont (float px, bool bold = false);

/** 고정폭 글꼴 (패턴 입력 칸). */
juce::Font monoFont (float px);

/** 그림 안의 글자: 높이(ascent + descent)를 직접 준다. 악보, 드럼 그림, 영상, 종이 악보처럼 그림의 치수에 맞출 때만 쓴다. */
juce::Font fontOfHeight (float height, bool bold = false, bool italic = false);

/** 글 꼬리표 쓰임의 글꼴. */
juce::Font fontFor (Text style);

/** 한 줄 글을 영역에 그린다. 넘치면 가로로 누르지 않고 끝을 줄인다. */
void drawTextLine (juce::Graphics&, const juce::String& text, juce::Rectangle<int> area,
                   juce::Justification justification = juce::Justification::centredLeft);

/** 글을 줄로 나눈다: 띄어쓰기와 줄바꿈에서만 나누고 낱말 가운데서는 끊지 않는다. 폭보다 긴 낱말은 그 줄 하나를 차지한다
    (그릴 때 끝을 줄인다). maxLines를 넘는 글은 마지막 줄에 붙인다. 첫 줄의 폭만 따로 줄 수 있다 (firstWidth, 0이면 width). */
juce::StringArray wrapText (const juce::String& text, const juce::Font& font, int width, int maxLines, int firstWidth = 0);

/** 여러 줄 글: wrapText로 maxLines 줄까지 나눠 그리고, 넘치는 줄은 끝을 줄인다 (가로로 누르지 않는다). */
void drawTextBlock (juce::Graphics&, const juce::String& text, const juce::Font& font, juce::Colour colour,
                    juce::Rectangle<int> area, juce::Justification justification, int maxLines);

/** 글이 그 글꼴로 차지하는 폭 (올림). */
int textWidth (const juce::Font& font, const juce::String& text);

//==============================================================================
/** 악기의 색. 크래시와 차이나는 함께 심벌 색이다. */
juce::Colour instrumentColour (hvd::Instrument instrument);

/** 패드 id로 악기를 짐작해(hvd::instrumentOfPad) 그 색을 고른다. */
juce::Colour padColour (const juce::String& padId);

} // namespace ui
