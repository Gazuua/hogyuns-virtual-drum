#pragma once

#include <juce_graphics/juce_graphics.h>

#include <vector>

#include "core/Score.h"

/** 종이 악보: 악보 하나를 A4 세로 쪽들에 그려 PDF나 그림(PNG)으로 내보낸다.

    흰 종이에 검은 잉크로 그린다 (음표 머리는 고르면 악기 색). 첫 쪽 위에 제목과 템포를, 4/4가 아니면 박자표도 적고,
    여러 쪽이면 쪽마다 아래에 쪽 번호를 적는다. 악보는 화면과 같은 그림(ScoreView)이고, 재생선이나 고른 마디 같은
    화면에만 쓰는 표시는 없다.

    오선의 폭은 178mm다. 한 줄에 네 마디면 오선의 줄 사이가 1.8mm다. 마디를 덜 놓으면 마디가 넓어지고 음표는 2mm에서
    더 커지지 않는다. 더 놓으면 음표와 글자가 함께 작아진다 (여섯 마디 1.2mm, 여덟 마디 1mm).

    PDF는 쪽마다 그 쪽의 그림(200dpi) 하나를 넣은 것이다: 글자와 선이 그림이라 PDF 안에서 글을 찾을 수는 없다.
    그림은 쪽마다 PNG 한 장(150dpi, 1240 x 1754)이다.
*/
namespace scoresheet
{

/** 한 쪽에 놓이는 줄들. */
struct Page
{
    int firstRow = 0;    // 0부터
    int numRows = 0;
};

/** 줄들을 쪽에 나눈다: 첫 쪽에는 rowsOnFirstPage줄까지(제목이 있어 적다), 다음 쪽부터는 rowsOnOtherPages줄까지.
    마지막 쪽에 한 줄만 남으면 앞 쪽의 마지막 줄을 넘겨 두 줄로 한다 (앞 쪽에 세 줄 이상 있을 때). */
std::vector<Page> splitRows (int numRows, int rowsOnFirstPage, int rowsOnOtherPages);

/** 악보를 종이에 놓는 법. 마디 수와 한 줄의 마디 수만으로 정해진다 (그리지 않고 셈한다). 길이는 1/100인치. */
struct Layout
{
    int barsPerRow = 4;
    int numRows = 0;
    int viewWidth = 0, viewHeight = 0;    // 한 줄을 그리는 화면 악보(ScoreView)의 크기
    float scale = 1.0f;                   // 그것을 종이에 찍는 배율 (다섯 마디부터는 넓게 그려 줄여 찍는다)
    float rowHeight = 0.0f;               // 종이에서 한 줄의 높이
    int rowsOnFirstPage = 0;              // 첫 쪽에 들어가는 줄 수
    int rowsOnOtherPages = 0;             // 다음 쪽들에 들어가는 줄 수
    std::vector<Page> pages;

    /** 그 쪽의 줄마다 위쪽 끝의 자리 (종이의 위에서부터).
        마지막 쪽이 아니면 줄들을 쪽의 높이에 고르게 펴고, 마지막 쪽은 꽉 찬 쪽과 같은 간격으로 위에서부터 놓는다. */
    std::vector<float> rowTops (int page) const;
};

Layout layoutFor (int numBars, int barsPerRow);

/** 종이의 크기 (1/100인치). */
juce::Point<float> pageSize();

//==============================================================================
struct Options
{
    juce::String title;        // 첫 쪽 위에 적을 이름
    int barsPerRow = 4;        // 한 줄의 마디 수 (악보 화면에서 고른 것)
    bool coloured = true;      // 음표 머리를 악기 색으로 (끄면 검정 한 가지)
};

/** 내보낸 결과. */
struct Result
{
    juce::String error;                // 못 했으면 이유
    int numPages = 0, numRows = 0;
    juce::Array<juce::File> files;     // 쓴 파일들 (쪽 순)
};

inline constexpr int pdfDotsPerInch = 200;      // 1654 x 2339
inline constexpr int imageDotsPerInch = 150;    // 1240 x 1754

/** 악보를 PDF 파일 하나로 적는다 (A4, 쪽마다 그림 하나. 색이 없는 쪽은 회색 한 채널이다). */
Result writePdf (const hvd::Score& score, const Options& options, const juce::File& file);

/** 악보를 쪽마다 PNG 한 장으로 적는다. 한 쪽이면 file 그대로, 여러 쪽이면 "<이름>-1.png", "<이름>-2.png" …로 적고
    file 자리에 있던 파일(전에 한 쪽으로 내보낸 것)은 지운다. */
Result writeImages (const hvd::Score& score, const Options& options, const juce::File& file);

} // namespace scoresheet
