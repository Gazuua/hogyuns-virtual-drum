#pragma once

#include <juce_core/juce_core.h>

#include "core/Score.h"

/** 화면을 찍어 볼 때 쓰는 보기 악보 (--screenshot --score demo): 48마디, 120 BPM, 첫 박이 2초.
    악보에 나올 수 있는 표기를 두루 넣었다 (심벌과 북, 열림·반열림, 고스트, 악센트, 플램, 롤, 셋잇단, 32분음표, 애매한 음표, 구간 이름표).
    song을 주면 그 곡에 이어 둔다. */
hvd::Score makeDemoScore (const juce::File& song);
