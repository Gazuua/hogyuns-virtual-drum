// 코어(엔진, 매핑, 키 코드, 큐) 자동 테스트.
//
// 외부 테스트 프레임워크를 쓰지 않는다. 코어만 담은 콘솔 프로그램 hvd_core_tests(scripts/test.ps1)로 돌리고,
// 본 프로그램에도 함께 넣어 `--coretests <보고서>`와 자체 검사로 돌린다.

#include "CoreTests.h"

#include "CoreTestList.h"
#include "CoreTestSupport.h"

using namespace coretests;

int hvd::runCoreTests (std::string& log)
{
    numChecks = 0;
    numFailures = 0;
    testLog = &log;

    // 테스트를 함수 포인터 표로 하나씩 부른다. volatile로 두어 컴파일러가 전부 한 함수 안에 펼치지 못하게 한다.
    // (펼치면 테스트마다 만드는 엔진들이 한 스택 프레임에 몰려 스택이 넘칠 수 있다.)
    using TestFunction = void (*)();
    static TestFunction volatile allTests[] = {
        testQueue,
        testKeyCodes,
        testReportInterval,
        testMapping,
        testHitAndVelocity,
        testOverlap,
        testDelay,
        testChokeGroup,
        testChokePad,
        testSympathetic,
        testSkipAndChokeCount,
        testRoundRobin,
        testLayers,
        testResampledPlayback,
        testPan,
        testVoiceStealing,
        testStealOrder,
        testRollKeepsCymbals,
        testKitSwap,
        testQueueOverflow,
        testParseBeats,
        testStrokeResolve,
        testSingleAndDownUp,
        testDoubleAndFlam,
        testRepeat,
        testRepeatSwell,
        testRepeatFollowsTempo,
        testRepeatStaysOnGrid,
        testRepeatFollow,
        testBuzz,
        testPattern,
        testModifiers,
        testPedal,
        testPedalReleasedSwap,
        testFootSplash,
        testMouseHit,
        testMouseTargets,
        testClickMatcher,
        testChordAccent,
        testTapTempo,
        testMetronome,
        testMetronomeFollowing,
        testHumanize,
        testMappingChangeStopsRunners,
        testMappingChangeKeepsHeldKeys,
        testPatternAfterEngineStop,
        testRunnerLimit,
        testPadParams,
        testFieldTables,
        testHitEventsAndPeaks,
        testHitAtAndAux,
        testHitOrigin,
        testEngineSecondsAcrossRates,
        testPrepareDropsQueuedHits,
        testStaleKitCommands,
        testNonFiniteVelocity,
        testEffects,
        testPeakLimiter,
        testTrackPlayback,
        testTrackSpeed,
        testTrackLoopAndSeek,
        testTrackLoopReturn,
        testTrackResample,
        testReplay,
        testTrackLeadIn,
        testTrackRequests,
        testTrackSpeedPosition,
        testTrackLoopSeam,
        testTrackSeekWhilePaused,
        testTrackPrepareAgain,
        testTrackSwapFades,
        testTrackWaveform,
        testSyncRing,
        testDrumParts,
        testScoreVoices,
        testPadKinds,
        testStandardPads,
        testMetronomeTiming,
        testPracticeStats,
        testTempoMap,
        testTempoFit,
        testTempoFitMeter,
        testTempoFitChanges,
        testScoreModel,
        testQuantize,
        testQuantizeBeatCells,
        testStaffPlaces,
        testLayoutBars,
        testScoreEdit,
        testScoreNoteEdit,
        testScoreMarks,
        testCompoundMeter,
        testScoreTempoAndBars,
        testSpeedTrainer,
        testLoudness,
        testLayerSteps,
        testDrumScene,
        testSceneTargets,
        testDrummerFeet,
        testDrummerHands,
        testDrummerGroove,
        testDrummerCymbals,
        testBodySculpt,
        testStagePeople,
        testStageShow,
        testStageEffects,
    };

    for (auto& entry : allTests)
    {
        const TestFunction test = entry;
        test();
    }

    log += std::to_string (numChecks) + " checks, " + std::to_string (numFailures) + " failures\n";
    testLog = nullptr;
    return numFailures;
}
