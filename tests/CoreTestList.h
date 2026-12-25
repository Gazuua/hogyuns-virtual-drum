#pragma once

// 코어 자동 테스트의 검사 함수들. 파일마다 묶음 하나이고, CoreTests.cpp의 표가 부른다.

namespace coretests
{

// EngineTests.cpp
void testQueue();
void testKeyCodes();
void testReportInterval();
void testMapping();
void testHitAndVelocity();
void testOverlap();
void testDelay();
void testChokeGroup();
void testChokePad();
void testSympathetic();
void testSkipAndChokeCount();
void testRoundRobin();
void testLayers();
void testResampledPlayback();
void testPan();
void testVoiceStealing();
void testStealOrder();
void testRollKeepsCymbals();
void testKitSwap();
void testQueueOverflow();

// PerformerTests.cpp
void testParseBeats();
void testStrokeResolve();
void testSingleAndDownUp();
void testDoubleAndFlam();
void testRepeat();
void testRepeatSwell();
void testRepeatFollowsTempo();
void testRepeatStaysOnGrid();
void testRepeatFollow();
void testBuzz();
void testPattern();
void testModifiers();
void testPedal();
void testPedalReleasedSwap();
void testFootSplash();
void testMouseHit();
void testMouseTargets();
void testClickMatcher();
void testChordAccent();
void testTapTempo();
void testMetronome();
void testMetronomeFollowing();
void testHumanize();
void testMappingChangeStopsRunners();
void testMappingChangeKeepsHeldKeys();
void testPatternAfterEngineStop();
void testRunnerLimit();

// MixTests.cpp
void testPadParams();
void testFieldTables();
void testHitEventsAndPeaks();
void testHitAtAndAux();
void testHitOrigin();
void testEngineSecondsAcrossRates();
void testPrepareDropsQueuedHits();
void testStaleKitCommands();
void testNonFiniteVelocity();
void testEffects();
void testPeakLimiter();

// TrackTests.cpp
void testTrackPlayback();
void testTrackSpeed();
void testTrackLoopAndSeek();
void testTrackLoopReturn();
void testTrackResample();
void testReplay();
void testTrackLeadIn();
void testTrackRequests();
void testTrackSpeedPosition();
void testTrackLoopSeam();
void testTrackSeekWhilePaused();
void testTrackPrepareAgain();
void testTrackSwapFades();
void testTrackWaveform();
void testSyncRing();

// TimingTests.cpp
void testScoreVoices();
void testDrumParts();
void testPadKinds();
void testStandardPads();
void testMetronomeTiming();
void testLoudness();
void testLayerSteps();
void testSpeedTrainer();
void testPracticeStats();
void testTempoMap();

// TempoFitTests.cpp
void testTempoFit();
void testTempoFitMeter();
void testTempoFitChanges();

// QuantizeTests.cpp
void testScoreModel();
void testQuantize();
void testQuantizeBeatCells();

// SceneTests.cpp
void testDrumScene();
void testSceneTargets();
void testDrummerFeet();
void testDrummerHands();
void testDrummerGroove();
void testDrummerCymbals();
void testBodySculpt();
void testStagePeople();
void testStageShow();
void testStageEffects();

// ScoreTests.cpp
void testStaffPlaces();
void testLayoutBars();
void testScoreEdit();
void testScoreTempoAndBars();
void testScoreNoteEdit();
void testScoreMarks();
void testCompoundMeter();

} // namespace coretests
