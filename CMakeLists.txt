cmake_minimum_required(VERSION 3.25)
project(Syllabender VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SYLLABENDER_BUILD_PLUGIN "Build APP, AUv2, and VST3 targets" ON)
option(SYLLABENDER_BUILD_TESTS "Build dependency-free DSP tests" ON)
option(SYLLABENDER_BUILD_TOOLS "Build voice-pack utilities" ON)
set(SYLLABENDER_BRIGHT_SINGER_DIR
  "${CMAKE_SOURCE_DIR}/examples/BrightSinger.syllabenderpack"
  CACHE PATH "Bright Singer voice pack embedded in macOS bundles"
)

add_library(syllabender_core STATIC
  src/core/OnsetDetector.cpp
  src/core/PhraseSequencer.cpp
  src/core/PitchTracker.cpp
  src/core/ProceduralVoice.cpp
  src/core/SampleVoice.cpp
  src/core/SyllabenderEngine.cpp
  src/core/VoicePack.cpp
)
target_include_directories(syllabender_core PUBLIC src)
target_compile_features(syllabender_core PUBLIC cxx_std_17)
target_compile_options(syllabender_core PRIVATE
  $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wall;-Wextra;-Wpedantic>
)

if(SYLLABENDER_BUILD_TESTS)
  enable_testing()
  add_executable(syllabender_tests tests/CoreTests.cpp)
  target_link_libraries(syllabender_tests PRIVATE syllabender_core)
  target_compile_definitions(syllabender_tests PRIVATE SYLLABENDER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_test(NAME syllabender_core COMMAND syllabender_tests)
endif()

if(SYLLABENDER_BUILD_TOOLS)
  add_executable(syllabender_pack_tool tools/SyllabenderPackTool.cpp)
  target_link_libraries(syllabender_pack_tool PRIVATE syllabender_core)
  add_executable(syllabender_benchmark tools/SyllabenderBenchmark.cpp)
  target_link_libraries(syllabender_benchmark PRIVATE syllabender_core)
  target_compile_definitions(syllabender_benchmark PRIVATE SYLLABENDER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  add_executable(syllabender_voice_zone_tool tools/VoiceZoneRenderer.cpp)
  target_include_directories(syllabender_voice_zone_tool PRIVATE
    third_party/signalsmith-stretch
    third_party/signalsmith-linear/include
  )
  target_compile_options(syllabender_voice_zone_tool PRIVATE
    $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wall;-Wextra;-Wpedantic>
  )
  if(SYLLABENDER_BUILD_TESTS AND EXISTS "${CMAKE_SOURCE_DIR}/examples/PaperRobot.syllabenderpack/samples/ah.wav")
    add_test(NAME syllabender_example_pack
      COMMAND syllabender_pack_tool validate "${CMAKE_SOURCE_DIR}/examples/PaperRobot.syllabenderpack")
  endif()
  if(SYLLABENDER_BUILD_TESTS AND EXISTS "${CMAKE_SOURCE_DIR}/examples/BrightSinger.syllabenderpack/manifest.json")
    add_test(NAME syllabender_bright_singer_pack
      COMMAND syllabender_pack_tool validate "${CMAKE_SOURCE_DIR}/examples/BrightSinger.syllabenderpack")
  endif()
endif()

if(SYLLABENDER_BUILD_PLUGIN)
  # Release packaging and the explicit installer own deployment. A normal build
  # must never mutate the user's plug-in folders as a side effect.
  set(IPLUG_DEPLOY_PLUGINS OFF CACHE BOOL "Deploy built plug-ins automatically" FORCE)
  set(IPLUG2_DIR "${CMAKE_SOURCE_DIR}/third_party/iPlug2" CACHE PATH "Pinned iPlug2 checkout")
  if(NOT EXISTS "${IPLUG2_DIR}/iPlug2.cmake")
    message(FATAL_ERROR "iPlug2 is missing. Run scripts/bootstrap-deps.sh first, or configure with -DSYLLABENDER_BUILD_PLUGIN=OFF.")
  endif()

  include("${IPLUG2_DIR}/iPlug2.cmake")
  find_package(iPlug2 REQUIRED)

  iplug_add_plugin(Syllabender
    SOURCES
      src/plugin/SyllabenderPlugin.cpp
      src/plugin/SyllabenderPlugin.h
      resources/resource.h
    RESOURCES
      resources/fonts/Roboto-Regular.ttf
      resources/fonts/Roboto-Bold.ttf
      resources/fonts/LICENSE.txt
      resources/syllabender-background.png
      resources/syllabender-background-dark.png
    LINK
      syllabender_core
    FORMATS
      APP AU VST3
  )

  if(APPLE)
    set(BRIGHT_SINGER_METADATA
      "${SYLLABENDER_BRIGHT_SINGER_DIR}/manifest.json"
      "${SYLLABENDER_BRIGHT_SINGER_DIR}/LICENSE"
      "${SYLLABENDER_BRIGHT_SINGER_DIR}/README.md"
    )
    foreach(BRIGHT_SINGER_FILE ${BRIGHT_SINGER_METADATA})
      if(NOT EXISTS "${BRIGHT_SINGER_FILE}")
        message(FATAL_ERROR "Bright Singer resource is missing: ${BRIGHT_SINGER_FILE}")
      endif()
    endforeach()
    file(GLOB BRIGHT_SINGER_SAMPLES CONFIGURE_DEPENDS
      "${SYLLABENDER_BRIGHT_SINGER_DIR}/samples/*.wav")
    if(NOT BRIGHT_SINGER_SAMPLES)
      message(FATAL_ERROR "Bright Singer has no WAV samples: ${SYLLABENDER_BRIGHT_SINGER_DIR}")
    endif()
    set_source_files_properties(${BRIGHT_SINGER_METADATA} PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources/BrightSinger.syllabenderpack"
    )
    set_source_files_properties(${BRIGHT_SINGER_SAMPLES} PROPERTIES
      MACOSX_PACKAGE_LOCATION "Resources/BrightSinger.syllabenderpack/samples"
    )
    foreach(SYLLABENDER_TARGET Syllabender-app Syllabender-au Syllabender-vst3)
      target_sources(${SYLLABENDER_TARGET} PRIVATE ${BRIGHT_SINGER_METADATA} ${BRIGHT_SINGER_SAMPLES})
    endforeach()
  endif()
endif()
