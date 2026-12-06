#pragma once

#include <functional>

#include "Session.h"
#include "Ui.h"

/** 악보의 자동연주와 받아 적기를 다루는 공통 동작. 악보 화면과 연주 화면의 버튼이 함께 쓴다.
    무엇을 받아 적는지는 Session이 그때의 곡과 악보로 정한다 (Session::getScoreRecordingTarget). */
namespace scorecontrols
{

/** 자동연주가 대신 칠 악기를 짧게: "전부", "발만", "손만", 하나면 그 이름("킥"), 여럿이면 "악기 3", 없으면 "없음". */
juce::String voicesText (hvd::ScoreVoices voices);

/** 대신 칠 악기를 고르는 메뉴를 target 아래에 띄운다: 전부 · 발만 · 손만, 그리고 악기마다 켜고 끄기. */
void showVoicesMenu (Session& session, juce::Component& target);

/** [자동연주] 버튼의 글자와 켜짐을 지금 상태로 맞춘다. 고른 악보를 지금 들을 수 있을 때만 켜진다
    (악보의 곡이 열려 있거나 곡 없는 악보). 받아 적는 동안에는 꺼진다. tick에서 불러도 된다. */
void updatePlayButton (juce::TextButton& button, Session& session);

/** [받아 적기] 버튼을 만든다. 받아 적는 동안에는 빨간 바탕의 [마치기]가 된다 (updateRecordButton). */
void setupRecordButton (juce::Component& parent, juce::TextButton& button, std::function<void()> onClick);

/** 버튼의 글자, 켜짐, 설명을 지금 상태로 맞춘다. tick에서 불러도 된다. */
void updateRecordButton (juce::TextButton& button, Session& session);

/** 받아 적기를 시작하거나 마친다. 못 하면 알림 창으로 알린다. fromTick은 고른 악보에 더할 때 시작할 자리다. */
void toggleRecording (Session& session, double fromTick);

/** 받아 적는 중에 보일 글: "받아 적는 중 · 12타" (새 악보를 만드는 중이면 "새 악보 받아 적는 중 · 12타",
    카운트인 동안에는 "한 마디 세는 중"). 아니면 빈 글. */
juce::String recordingText (Session& session);

} // namespace scorecontrols
