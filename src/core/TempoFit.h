#pragma once

#include <vector>

#include "DrumParts.h"
#include "TempoMap.h"

namespace hvd
{

/** 박자를 찾을 타격 하나: 곡 안의 위치(곡 없이 쳤으면 엔진 시계의 초)와 악기. */
struct TempoFitHit
{
    double seconds = 0.0;
    DrumPart part = DrumPart::snare;
};

struct TempoFitOptions
{
    double minBpm = 70.0;     // 박(4분음표)의 템포를 이 안에서 고른다
    double maxBpm = 220.0;
    double hintBpm = 0.0;     // 알고 있는 템포. 0보다 크고 찾은 격자와 맞으면 두 배·절반 가운데 이것에 가장 가까운 쪽을 고른다
};

/** 타격들에서 찾은 박 격자. */
struct TempoFit
{
    bool found = false;
    TempoMap map;                // 템포가 일정한 격자. 박 0은 0초 이후의 첫 마디 첫 박
    int division = 4;            // 박 하나의 칸 수: 4(16분음표) 또는 3(셋잇단)
    double cellSeconds = 0.0;    // 타격이 가장 잘 모인 칸의 길이 (박의 1/8 ~ 2배)
    double strength = 0.0;       // 타격이 그 칸에 모인 정도 (0 ~ 1)
    double medianAbsMs = 0.0;    // 타격이 칸(박 / division)에서 벗어난 정도의 가운뎃값
};

/** 곡 소리를 보지 않고, 친 타격만으로 템포와 박의 자리를 찾는다. 템포가 일정하다고 본다.

    1. 타격 사이의 간격들이 가장 뚜렷하게 되풀이되는 길이(칸)의 후보를 고른다.
    2. 후보마다 타격 전체가 그 칸에 얼마나 모이는지 재서 하나를 고르고 최소제곱으로 다듬는다.
    3. 칸이 박의 몇 분의 일인지 정한다: 알고 있는 템포(hintBpm)와 맞는 쪽, 없으면 킥·스네어가 모이는 배수 가운데
       스네어가 두 박마다 오고(백비트) 135 BPM에 가까운 쪽.
    4. 킥과 크래시가 첫 박에, 스네어가 2·4박에 오는 쪽으로 마디의 자리를 고른다 (4/4로 본다).

    타격이 24개보다 적거나, 4초보다 짧거나, 어느 칸에도 모이지 않으면 found가 false다.
    두 배·절반과 첫 박의 자리는 틀릴 수 있다 (고치는 것은 쓰는 쪽의 몫이다).
*/
TempoFit fitTempo (const std::vector<TempoFitHit>& hits, const TempoFitOptions& options = {});

} // namespace hvd
