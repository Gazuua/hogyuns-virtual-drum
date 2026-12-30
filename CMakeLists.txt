cmake_minimum_required(VERSION 3.22)

project(HogyunsVirtualDrum VERSION 0.3.5 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Visual C++ 런타임을 실행 파일에 넣는다. 런타임이 깔려 있지 않은 PC에서도 바로 켜진다.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Release에서는 링크 시점 최적화를 켠다.
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

# 링크 시점 최적화를 증분으로 한다. 최적화는 그대로이고, 고친 함수와 거기에 걸린 것만 다시 만들어 링크가 빨라진다.
# (기본 /LTCG는 한 줄만 고쳐도 프로그램 전체를 다시 만든다.)
if(MSVC)
    set(CMAKE_CXX_LINK_OPTIONS_IPO "/INCREMENTAL:NO" "/LTCG:INCREMENTAL")
endif()

# JUCE는 고정 버전(9.0.6)을 external/JUCE 에 내려받아 쓴다.
# 폴더가 없으면 scripts/fetch-juce.ps1 을 먼저 실행한다.
set(JUCE_MODULES_DIR "${CMAKE_SOURCE_DIR}/external/JUCE/modules")
set(HVD_JUCE_VERSION "9.0.6")

if(NOT EXISTS "${JUCE_MODULES_DIR}/juce_core/juce_core.h")
    message(FATAL_ERROR "external/JUCE not found. Run scripts/fetch-juce.ps1 first.")
endif()

file(STRINGS "${JUCE_MODULES_DIR}/juce_core/system/juce_StandardHeader.h" HVD_JUCE_VERSION_LINES
     REGEX "#define JUCE_(MAJOR_VERSION|MINOR_VERSION|BUILDNUMBER) ")
string(REGEX REPLACE ".*JUCE_MAJOR_VERSION +([0-9]+).*JUCE_MINOR_VERSION +([0-9]+).*JUCE_BUILDNUMBER +([0-9]+).*" "\\1.\\2.\\3"
       HVD_JUCE_FOUND_VERSION "${HVD_JUCE_VERSION_LINES}")

if(NOT HVD_JUCE_FOUND_VERSION VERSION_EQUAL HVD_JUCE_VERSION)
    message(WARNING "external/JUCE is ${HVD_JUCE_FOUND_VERSION}, but this program is made for JUCE ${HVD_JUCE_VERSION}. "
                    "Run scripts/fetch-juce.ps1 after removing external/JUCE.")
endif()

# 코어: 사운드 엔진, 매핑, 키 코드, 이펙트, 반주 재생. JUCE를 쓰지 않아서 따로 자동 테스트한다.
add_library(hvd_core STATIC
    src/core/BodySculpt.cpp
    src/core/DrumParts.cpp
    src/core/DrumScene.cpp
    src/core/DrummerMotion.cpp
    src/core/Effects.cpp
    src/core/Engine.cpp
    src/core/InputTiming.cpp
    src/core/KeyCode.cpp
    src/core/Loudness.cpp
    src/core/Mapping.cpp
    src/core/PadKinds.cpp
    src/core/Performer.cpp
    src/core/PracticeStats.cpp
    src/core/ScoreLayout.cpp
    src/core/ScoreQuantize.cpp
    src/core/StageEffects.cpp
    src/core/StagePeople.cpp
    src/core/StageShow.cpp
    src/core/TempoFit.cpp
    src/core/TrackPlayer.cpp)

target_include_directories(hvd_core PUBLIC src)
target_compile_options(hvd_core PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8;/W4>")

# 코어 자동 테스트의 소스. 본 프로그램(`--coretests`, 자체 검사)과 hvd_core_tests(scripts/test.ps1)에 함께 넣는다.
set(HVD_CORE_TEST_SOURCES
    tests/CoreTests.cpp
    tests/EngineTests.cpp
    tests/MixTests.cpp
    tests/PerformerTests.cpp
    tests/QuantizeTests.cpp
    tests/SceneTests.cpp
    tests/ScoreTests.cpp
    tests/TempoFitTests.cpp
    tests/TimingTests.cpp
    tests/TrackTests.cpp)

# JUCE 모듈.
#
# JUCE가 제공하는 CMake 함수(juce_add_gui_app 등)는 쓰지 않고, 필요한 모듈의 소스를 여기서 직접 컴파일한다.
# 그 함수들은 구성 단계에서 보조 도구(juceaide)를 따로 빌드해 실행하는데, 그것 없이도 구성과 빌드가 되게 했다.
# 모듈마다 모듈 폴더 바로 아래의 "<모듈 이름>*.cpp / *.c" 가 컴파일 단위다 (JUCE 모듈 형식).
set(HVD_JUCE_MODULES
    juce_core
    juce_cryptography
    juce_events
    juce_data_structures
    juce_graphics
    juce_gui_basics
    juce_gui_extra
    juce_audio_basics
    juce_audio_devices
    juce_audio_formats
    juce_audio_processors_headless
    juce_audio_processors
    juce_audio_utils)

add_library(hvd_juce OBJECT)

foreach(module IN LISTS HVD_JUCE_MODULES)
    file(GLOB module_sources CONFIGURE_DEPENDS
        "${JUCE_MODULES_DIR}/${module}/${module}*.cpp"
        "${JUCE_MODULES_DIR}/${module}/${module}*.c")

    if(NOT module_sources)
        message(FATAL_ERROR "JUCE module not found: ${module}")
    endif()

    target_sources(hvd_juce PRIVATE ${module_sources})
    target_compile_definitions(hvd_juce PUBLIC JUCE_MODULE_AVAILABLE_${module}=1)
endforeach()

target_include_directories(hvd_juce SYSTEM PUBLIC "${JUCE_MODULES_DIR}")

# 모듈과 앱이 같은 설정으로 컴파일돼야 하므로 PUBLIC으로 둔다.
target_compile_definitions(hvd_juce
    PUBLIC
        JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        JUCE_STANDALONE_APPLICATION=1
        $<$<CONFIG:Debug>:DEBUG=1>
        $<$<CONFIG:Debug>:_DEBUG=1>
        $<$<NOT:$<CONFIG:Debug>>:NDEBUG=1>
        $<$<NOT:$<CONFIG:Debug>>:_NDEBUG=1>
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        # 내장 사운드만 쓰므로 ASIO는 넣지 않는다. WASAPI(공유, 저지연 공유, 독점)를 쓴다.
        JUCE_ASIO=0
        # DirectSound도 넣지 않는다. 장치를 훑을 때 옛 소리 API(winmm)를 거치는데, 그 API는 Windows MIDI 서비스가
        # 뜨는 동안(부팅하고 처음 10초) 통째로 잠겨 있어 오디오 장치 열기가 그만큼 멈춘다.
        JUCE_DIRECTSOUND=0
        # MP3 샘플과 반주도 읽을 수 있게 한다.
        JUCE_USE_MP3AUDIOFORMAT=1
        # 출력은 스테레오만 쓴다. JUCE는 장치를 열 때 채널 수를 64개까지 하나씩 물어보는데,
        # 독점 모드에서는 그것만 1초가 걸린다. scripts/juce-patches의 수정이 이 값을 읽는다.
        JUCE_WASAPI_MAX_CHANNELS_TO_QUERY=2
        # 부팅하고 처음 MIDI 장치를 물으면 Windows MIDI 서비스가 뜰 때까지 10초를 기다린다.
        # 창이 그것을 기다리지 않게, 서비스가 꺼져 있으면 다른 스레드에서 깨운다 (같은 폴더의 수정).
        JUCE_WINMM_MIDI_WAKE_SERVICE_IN_BACKGROUND=1)

# 위 두 값을 읽는 수정이 JUCE에 붙어 있는지 본다. scripts/build.ps1과 fetch-juce.ps1이 붙인다.
# 두 파일이 바뀌면(수정을 되돌리면) 다음 빌드가 다시 구성하며 이 확인을 다시 한다.
set(HVD_JUCE_PATCHED_FILES
    "${JUCE_MODULES_DIR}/juce_audio_devices/native/juce_WASAPI_windows.cpp"
    "${JUCE_MODULES_DIR}/juce_audio_devices/native/juce_Midi_windows.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HVD_JUCE_PATCHED_FILES})

file(STRINGS "${JUCE_MODULES_DIR}/juce_audio_devices/native/juce_WASAPI_windows.cpp" HVD_JUCE_PATCHED_AUDIO
     REGEX "JUCE_WASAPI_MAX_CHANNELS_TO_QUERY" LIMIT_COUNT 1)
file(STRINGS "${JUCE_MODULES_DIR}/juce_audio_devices/native/juce_Midi_windows.cpp" HVD_JUCE_PATCHED_MIDI
     REGEX "JUCE_WINMM_MIDI_WAKE_SERVICE_IN_BACKGROUND" LIMIT_COUNT 1)

if(NOT HVD_JUCE_PATCHED_AUDIO OR NOT HVD_JUCE_PATCHED_MIDI)
    message(WARNING "external/JUCE is missing the patches in scripts/juce-patches (run scripts/patch-juce.ps1). "
                    "The program still works, but it starts about a second slower in exclusive mode, "
                    "and ten seconds slower the first time after Windows boots.")
endif()

target_compile_options(hvd_juce PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/bigobj;/EHsc;/W1>")

# 실행 파일 이름. 프로그램이 켜져 있으면 실행 파일을 덮어쓸 수 없으므로, 그동안에는
# scripts/build.ps1 -ProductName HogyunsVirtualDrumDev 처럼 다른 이름으로 빌드해 검사한다.
set(HVD_PRODUCT_NAME "HogyunsVirtualDrum" CACHE STRING "Name of the executable")

add_executable(HogyunsVirtualDrum WIN32
    src/app/AccessibilityKeys.cpp
    src/app/AppMark.cpp
    src/app/AppSettings.cpp
    src/app/AudioHost.cpp
    src/app/BackingLibrary.cpp
    src/app/ComponentGallery.cpp
    src/app/Backups.cpp
    src/app/CommandLine.cpp
    src/app/DesignCheck.cpp
    src/app/DocumentBar.cpp
    src/app/DocumentCheck.cpp
    src/app/Documents.cpp
    src/app/EditPagesCheck.cpp
    src/app/DrumSeparator.cpp
    src/app/InputCheck.cpp
    src/app/Icons.cpp
    src/app/KeymapLoader.cpp
    src/app/KeyboardView.cpp
    src/app/KeysPage.cpp
    src/app/KitCheck.cpp
    src/app/KitCopier.cpp
    src/app/KitLoader.cpp
    src/app/KitPack.cpp
    src/app/KitArt.cpp
    src/app/KitPage.cpp
    src/app/KitView.cpp
    src/app/LogCheck.cpp
    src/app/LookAndFeel.cpp
    src/app/LoopTrainer.cpp
    src/app/LoudnessTool.cpp
    src/app/KitLayout.cpp
    src/app/Mp4Writer.cpp
    src/app/VideoExport.cpp
    src/app/Main.cpp
    src/app/MainComponent.cpp
    src/app/MasterGainSlider.cpp
    src/app/MixerPage.cpp
    src/app/MouseCheck.cpp
    src/app/MouseRouter.cpp
    src/app/MusicFile.cpp
    src/app/NumberField.cpp
    src/app/OffscreenGl.cpp
    src/app/PadGrid.cpp
    src/app/PlayCheck.cpp
    src/app/PlayLog.cpp
    src/app/PlayPage.cpp
    src/app/PracticeLog.cpp
    src/app/PracticePage.cpp
    src/app/SceneCheck.cpp
    src/app/SceneFrames.cpp
    src/app/SceneRenderer.cpp
    src/app/SceneShaders.cpp
    src/app/ScoreCheck.cpp
    src/app/ScoreCheckFiles.cpp
    src/app/ScoreCheckLive.cpp
    src/app/ScoreCheckPages.cpp
    src/app/ScoreCheckRecording.cpp
    src/app/ScoreCheckStore.cpp
    src/app/ScoreControls.cpp
    src/app/ScoreDemo.cpp
    src/app/ScoreEditBar.cpp
    src/app/ScoreFile.cpp
    src/app/ScoreImport.cpp
    src/app/ScoreMidi.cpp
    src/app/ScorePage.cpp
    src/app/ScorePageMenus.cpp
    src/app/ScorePlayer.cpp
    src/app/ScoreSheet.cpp
    src/app/ScoreStand.cpp
    src/app/ScoreStore.cpp
    src/app/ScoreTool.cpp
    src/app/ScoreToolbar.cpp
    src/app/ScoreView.cpp
    src/app/RawKeyboard.cpp
    src/app/SampleCache.cpp
    src/app/SelfTest.cpp
    src/app/Session.cpp
    src/app/SessionInput.cpp
    src/app/SessionKit.cpp
    src/app/SessionMedia.cpp
    src/app/SessionScore.cpp
    src/app/SessionLog.cpp
    src/app/SfzImport.cpp
    src/app/ShellCheck.cpp
    src/app/Shortcuts.cpp
    src/app/StartupTrace.cpp
    src/app/StatusJobs.cpp
    src/app/TakeRecorder.cpp
    src/app/Theme.cpp
    src/app/TrackCheck.cpp
    src/app/Toast.cpp
    src/app/TrackControls.cpp
    src/app/UpdateCheck.cpp
    src/app/UpdatePanel.cpp
    src/app/Updater.cpp
    src/app/ToolRuns.cpp
    src/app/TrackPage.cpp
    src/app/Widgets.cpp
    src/app/WindowIcon.cpp
    # 실행 파일의 아이콘 (assets/icon.ico, `python -I tools/make_icon.py`로 만든다)과 버전 정보
    assets/app.rc
    # 코어 자동 테스트. `--coretests <보고서>` 옵션으로 돌린다 (자체 검사도 부른다).
    ${HVD_CORE_TEST_SOURCES})

set_target_properties(HogyunsVirtualDrum PROPERTIES
    OUTPUT_NAME "${HVD_PRODUCT_NAME}"
    # 예전(JUCE CMake 함수로 만들던 때)과 같은 자리에 실행 파일을 둔다.
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/HogyunsVirtualDrum_artefacts/${CMAKE_BUILD_TYPE}")

# 실행 파일 이름(HVD_PRODUCT_NAME)은 C++ 소스에 넘기지 않는다. 넘기면 이름을 바꿔 빌드할 때마다 앱 전체를 다시 컴파일한다.
target_compile_definitions(HogyunsVirtualDrum
    PRIVATE
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")

# 실행 파일의 버전 정보(작업 관리자와 파일 속성에 나오는 설명). assets/app.rc만 이 머리 파일을 읽는다.
if(HVD_PRODUCT_NAME STREQUAL "HogyunsVirtualDrum")
    set(HVD_FILE_DESCRIPTION "Hogyun's Virtual Drum")
else()
    set(HVD_FILE_DESCRIPTION "Hogyun's Virtual Drum (${HVD_PRODUCT_NAME})")
endif()

file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/generated/AppVersion.h" @ONLY CONTENT [[
#define HVD_VERSION_MAJOR @PROJECT_VERSION_MAJOR@
#define HVD_VERSION_MINOR @PROJECT_VERSION_MINOR@
#define HVD_VERSION_PATCH @PROJECT_VERSION_PATCH@
#define HVD_VERSION_STRING "@PROJECT_VERSION@"
#define HVD_FILE_DESCRIPTION "@HVD_FILE_DESCRIPTION@"
#define HVD_ORIGINAL_FILENAME "@HVD_PRODUCT_NAME@.exe"
]])

# OBJECT_DEPENDS: 이름을 바꿔 빌드하면 머리 파일이 바뀌므로, 아이콘을 다시 만들면 icon.ico가 바뀌므로
# app.rc를 다시 컴파일한다 (rc는 머리 파일과 아이콘 파일 의존을 알리지 않는다).
set_source_files_properties(assets/app.rc PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated"
    OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/generated/AppVersion.h;${CMAKE_SOURCE_DIR}/assets/icon.ico")

# 소스 파일의 한글 문자열을 UTF-8로 읽고 UTF-8로 내보낸다.
target_compile_options(HogyunsVirtualDrum PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8;/W4;/bigobj>")

target_link_libraries(HogyunsVirtualDrum PRIVATE hvd_core hvd_juce)

# 코어 자동 테스트만 담은 콘솔 프로그램. JUCE 없이 빌드되고 앱 전체를 링크하지 않아 빠르다 (scripts/test.ps1).
# 평소 빌드에는 넣지 않는다: cmake --build <폴더> --target hvd_core_tests
add_executable(hvd_core_tests EXCLUDE_FROM_ALL
    tests/CoreTestsMain.cpp
    ${HVD_CORE_TEST_SOURCES})

target_compile_options(hvd_core_tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8;/W4>")
target_link_libraries(hvd_core_tests PRIVATE hvd_core)
