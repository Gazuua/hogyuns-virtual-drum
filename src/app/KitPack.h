#pragma once

#include <juce_core/juce_core.h>

/** 킷 폴더를 ZIP 하나로 묶는다. 받은 사람의 PC에서 그대로 소리가 나야 하므로, 킷이 폴더 밖의 샘플을 쓰면
    (프리셋은 기본 킷의 것을 "../default/samples/…"로 쓴다) 그 파일도 넣고 ZIP 안 kit.json의 경로를 거기에 맞춘다.

    밖의 샘플은 지금 패드가 내는 것만 넣는다. 모아 둔 소리까지 넣으면 킷 하나가 800MB를 넘는다. 넣지 않은 소리는
    ZIP 안의 "sounds"에서 뺀다. 가져온 샘플의 출처(그 킷의 CREDITS.txt)도 함께 넣는다. 원래 킷은 건드리지 않는다.

    문제가 없으면 빈 글을 돌려준다. */
juce::String packKit (const juce::File& kitFolder, const juce::File& zipFile);
