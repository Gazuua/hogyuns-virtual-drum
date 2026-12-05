#pragma once

#include <juce_core/juce_core.h>

#include "core/Score.h"

/** 악보 파일(scores/<이름>.json)을 읽고 쓴다.

    {
      "version": 1,
      "name": "곡 이름",
      "song": { "file": "C:\\...\\곡.mp3", "size": 1234567, "seconds": 291.7 },    // 곡이 없는 악보에는 없다
      "beatsPerBar": 4,
      "tempo": [ { "seconds": 1.184, "beat": 0, "bpm": 123 } ],    // 박 격자의 기준점들. 박 0이 틱 0
      "bars": 96,
      "marks": [ [0, "인트로"], [8, "A"] ],                         // [마디(0부터), 글]
      "notes": [                                                    // 한 줄에 음표 하나, 틱 순
        [0, "kick", 1],                                             // [틱, 패드 id, 세기]
        [480, "snare", 0.9, 1],                                     // 넷째는 표시(ScoreNote의 flags)
        [960, "snare", 1, 0, [[85, 0.8]]]                           // 다섯째는 뒤따르는 타격들 [ms, 세기]
      ]
    }
*/
juce::String scoreToJson (const hvd::Score& score);

/** 읽지 못하면(JSON이 아니거나 객체가 아니다) false이고 score는 그대로다. 모르는 항목은 무시하고, 음표는 틱 순으로 줄 세운다. */
bool scoreFromJson (const juce::String& text, hvd::Score& score);

bool readScoreFile (const juce::File& file, hvd::Score& score);

/** 임시 파일에 쓴 뒤 바꿔치기한다. */
bool writeScoreFile (const juce::File& file, const hvd::Score& score);
