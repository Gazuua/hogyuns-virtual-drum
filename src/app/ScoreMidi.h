#pragma once

#include <juce_core/juce_core.h>

#include "core/Kit.h"
#include "core/Score.h"

/** 악보를 표준 MIDI 파일로 내보내고, 드럼 MIDI 파일을 악보로 들여온다. */

/** 악보를 MIDI 파일로 적는다 (트랙 하나, 채널 10, 박 하나 960틱. 첫 마디의 첫 박이 틱 0이다).
    템포(바뀌는 템포도)와 박자표를 넣고, 음표는 그 패드의 MIDI 번호로 적는다: 킷에 그 패드가 있으면 킷의 번호,
    없으면 표준 패드 표의 번호. 번호를 알 수 없는 패드의 음표는 빼고 skipped에 센다.
    플램 표시는 30ms 앞의 여린 음으로, 뒤따르는 타격(롤)은 친 간격대로 적는다. 못 쓰면 이유를 돌려준다. */
juce::String writeScoreMidi (const hvd::Score& score, const hvd::Kit* kit, const juce::File& file, int* skipped = nullptr);

/** 드럼 MIDI 파일을 악보로 읽는다. 채널 10의 음을 읽고(채널 10에 음이 없으면 모든 채널), MIDI 번호로 패드에 잇는다:
    킷에 그 번호의 패드가 있으면 그 패드, 없으면 표준 패드 표, 그것도 없으면 General MIDI 드럼 맵에서 가까운 악기.
    이을 수 없는 음은 빼고 unknown에 센다. 박 하나 960틱으로 바꾸고, 템포는 파일의 템포(바뀌면 기준점 여럿),
    박자표는 한 마디의 길이를 4분음표 수로 받는다 (6/8은 세 박). 곡은 이어지지 않는다. 이름은 파일 이름이다.
    못 읽으면 이유를 돌려준다. */
juce::String readScoreMidi (const juce::File& file, const hvd::Kit* kit, hvd::Score& score, int* unknown = nullptr);
