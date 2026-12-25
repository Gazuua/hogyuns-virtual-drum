#pragma once

#include <juce_core/juce_core.h>

#include <initializer_list>
#include <utility>
#include <vector>

class MainComponent;
class Session;

namespace hvd
{
class TempoMap;
}

/** 자체 검사(--selftest) 가운데 소리 장치 없이 도는 검사들. 문제가 없으면 true이고, 보고서에 한 줄씩 적는다.
    파일마다 주제 하나: InputCheck, KitCheck, DocumentCheck, TrackCheck, LogCheck, EditPagesCheck(화면). */
namespace selftest
{

// 검사들이 함께 쓰는 도우미 (KitCheck.cpp)
bool writeSineWav (const juce::File& file, std::initializer_list<float> levels, double secondsEach, double sampleRate);
bool writeSineWav (const juce::File& file, double seconds, double sampleRate);
std::pair<double, float> measureAudioFile (const juce::File& file);

// 키보드·마우스·대화 상자 키 (InputCheck.cpp)
bool checkKeyboardRules (juce::String& report);
bool checkMouseListening (juce::String& report);
bool checkDialogKeys (juce::String& report);

// 킷 읽기와 작은 킷 파일 (KitCheck.cpp)
bool checkKitOffline (const juce::File& kitFile, juce::String& report);
bool checkKitLoading (const juce::File& kitFile, const juce::File& temp, juce::String& report);
bool checkQuietPads (const juce::File& temp, juce::String& report);
bool checkSmallKitFiles (const juce::File& temp, juce::String& report);

// 킷·키 배열 문서, 백업, 설정 파일 (DocumentCheck.cpp)
bool checkDocuments (const juce::File& dataRoot, const juce::File& temp, juce::String& report);
bool checkBackups (const juce::File& temp, juce::String& report);
bool checkBackupRoundTrip (Session& session, juce::String& report);
bool checkProblemText (const juce::File& temp, juce::String& report);
bool checkSettingsFile (const juce::File& folder, juce::String& report);

// 반주: MP3, 드럼 뺀 반주, 파형 (TrackCheck.cpp)
bool checkMp3Start (juce::String& report);
bool checkBackingLibrary (const juce::File& temp, juce::String& report);
bool checkDrumless (const juce::File& temp, juce::String& report);
bool checkTrackWaveform (const juce::File& temp, juce::String& report);

// 새 버전 확인과 받기 (UpdateCheck.cpp)
bool checkUpdates (const juce::File& temp, juce::String& report);

// 영상의 3D 드럼 그림 (SceneCheck.cpp)
bool checkSceneFrames (juce::String& report);

// 연습 기록과 연주 로그 (LogCheck.cpp)
bool checkPracticeLog (const juce::File& folder, const juce::File& song, const hvd::TempoMap& grid, double songLength, juce::String& report);
bool checkPracticeLogGenerated (const juce::File& folder, const juce::File& song, const hvd::TempoMap& grid, double songLength, juce::String& report);
bool checkPracticeSeeks (const juce::File& folder, juce::String& report);
bool checkPlayLog (const juce::File& folder, int takeHits, const std::vector<double>& songHits, juce::String& report);

// 화면 다시 만들기 (EditPagesCheck.cpp)
bool checkPageRebuilds (MainComponent& main, const juce::File& temp, juce::String& report);

// 연주 화면의 자리(보면대 · 드럼 · 반주 줄 · 상태 줄 도구)와 반주 줄의 누르기 규칙, 최근 곡 (PlayCheck.cpp)
bool checkPlayPage (MainComponent& main, const juce::File& temp, juce::String& report);

} // namespace selftest

// 킷·키 배열·믹서 화면을 작은 킷으로 열어 보는 검사 (EditPagesCheck.cpp)
bool checkEditPages (const juce::File& temp, juce::String& report);

// 무대 2 디자인의 기반(토큰, 글꼴, 아이콘, 버튼, 알림)을 보는 검사 (DesignCheck.cpp)
bool checkDesign (MainComponent& main, juce::String& report);

// 화면 틀(윗줄, 상태 등, 상태 줄, 단축키, 설정 창)을 보는 검사 (ShellCheck.cpp)
bool checkShell (MainComponent& main, const juce::File& temp, juce::String& report);
