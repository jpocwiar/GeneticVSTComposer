cmake_minimum_required(VERSION 3.22)
if(CMAKE_HOST_APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
endif()
project(GeneticComposer VERSION 2.10.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CTest)
set(SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/GeneticVSTComposer-JUCE/Source")
add_library(composer_engine STATIC "${SOURCE_DIR}/ComposerEngine.cpp"
    "${SOURCE_DIR}/Arpeggio.cpp" "${SOURCE_DIR}/Arpeggio.h"
    "${SOURCE_DIR}/TuningSystem.cpp" "${SOURCE_DIR}/TuningSystem.h"
    "${SOURCE_DIR}/PitchTheory.cpp" "${SOURCE_DIR}/PitchTheory.h"
    "${SOURCE_DIR}/ChordGenerator.cpp" "${SOURCE_DIR}/ChordGenerator.h"
    "${SOURCE_DIR}/MelodyAdaptation.cpp"
    "${SOURCE_DIR}/RiffFamily.cpp"
    "${SOURCE_DIR}/PhraseShaping.cpp"
    "${SOURCE_DIR}/CompositionTools.cpp" "${SOURCE_DIR}/CompositionTools.h"
    "${SOURCE_DIR}/MicrotonalEngine.cpp" "${SOURCE_DIR}/MicrotonalEngine.h"
    "${SOURCE_DIR}/TheoryModule.cpp" "${SOURCE_DIR}/TheoryModule.h"
    "${SOURCE_DIR}/WesternModule.cpp" "${SOURCE_DIR}/GeneralModule.cpp"
    "${SOURCE_DIR}/HarmonicSearch.h" "${SOURCE_DIR}/HarmonyModelData.h")
target_include_directories(composer_engine PUBLIC "${SOURCE_DIR}")
set_target_properties(composer_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
find_package(Threads REQUIRED)
target_link_libraries(composer_engine PUBLIC Threads::Threads)
if(BUILD_TESTING)
    add_executable(microtonal_engine_tests tests/MicrotonalEngineTests.cpp)
    target_link_libraries(microtonal_engine_tests PRIVATE composer_engine)
    add_test(NAME microtonal_engine COMMAND microtonal_engine_tests)
    # Bit-identical engine fingerprints, one reference file per toolchain (see the test header).
    add_executable(golden_tests tests/GoldenTests.cpp)
    target_link_libraries(golden_tests PRIVATE composer_engine)
    add_test(NAME golden COMMAND golden_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
    set_tests_properties(golden PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(arpeggio_tests tests/ArpeggioTests.cpp)
    target_link_libraries(arpeggio_tests PRIVATE composer_engine)
    add_test(NAME arpeggio COMMAND arpeggio_tests)
    add_executable(pitch_theory_tests tests/PitchTheoryTests.cpp)
    target_link_libraries(pitch_theory_tests PRIVATE composer_engine)
    add_test(NAME pitch_theory COMMAND pitch_theory_tests)
    add_executable(theory_module_tests tests/TheoryModuleTests.cpp)
    target_link_libraries(theory_module_tests PRIVATE composer_engine)
    add_test(NAME theory_modules COMMAND theory_module_tests)
    add_executable(engine_tests tests/EngineTests.cpp tests/SearchTests.cpp tests/ChordGeneratorTests.cpp
        tests/MusicalArchitectureTests.cpp tests/MelodyAdaptationTests.cpp tests/FuzzTests.cpp
        tests/CompositionEngineTests.cpp)
    target_link_libraries(engine_tests PRIVATE composer_engine)
    # Tests keep Clips/Banks and whole Processors on the main-thread stack; match the
    # 8 MB macOS default instead of the 1 MB Windows one.
    if(MSVC)
        target_link_options(engine_tests PRIVATE /STACK:8388608)
        target_link_options(microtonal_engine_tests PRIVATE /STACK:8388608)
        target_link_options(golden_tests PRIVATE /STACK:8388608)
        target_link_options(theory_module_tests PRIVATE /STACK:8388608)
        target_link_options(arpeggio_tests PRIVATE /STACK:8388608)
    endif()
    add_test(NAME engine COMMAND engine_tests engine)
    add_test(NAME harmony COMMAND engine_tests harmony)
    add_test(NAME search COMMAND engine_tests search)
    add_test(NAME architecture COMMAND engine_tests architecture)
    add_test(NAME fuzz COMMAND engine_tests fuzz)
    add_test(NAME composition_engine COMMAND engine_tests composition)
    find_package(Python3 3.9 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME ai_protocol COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ai_midi_bridge.py")
    endif()
endif()
# Measurements only. Not part of the default build or CTest.
add_executable(composer_probe EXCLUDE_FROM_ALL "${CMAKE_CURRENT_SOURCE_DIR}/scripts/probe-musical-engine.cpp")
target_link_libraries(composer_probe PRIVATE composer_engine)

option(COMPOSER_BUILD_PLUGIN "Build JUCE plugins and standalone" ON)
if(NOT COMPOSER_BUILD_PLUGIN)
    return()
endif()
set(JUCE_SOURCE_DIR "" CACHE PATH "Existing JUCE 8.0.13 source checkout")
if(JUCE_SOURCE_DIR)
    add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/juce")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.13 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(COMPOSER_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND COMPOSER_FORMATS AU)
endif()
juce_add_plugin(GeneticComposer
    COMPANY_NAME "Genetic Composer"
    BUNDLE_ID "com.geneticcomposer.plugin"
    PLUGIN_MANUFACTURER_CODE Gnco
    PLUGIN_CODE Gnc2
    PRODUCT_NAME "Genetic Composer"
    DESCRIPTION "Evolutionary MIDI composition instrument"
    IS_SYNTH TRUE IS_MIDI_EFFECT FALSE
    NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Tools
    FORMATS ${COMPOSER_FORMATS})
juce_generate_juce_header(GeneticComposer)
# The in-plugin guide is plain text, one "## title" line per chapter.
juce_add_binary_data(GeneticComposerResources SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/GeneticVSTComposer-JUCE/Resources/guide_en.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/GeneticVSTComposer-JUCE/Resources/guide_pl.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/ai-midi-bridge.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/licenses/SkyTNT-Apache-2.0.txt")
target_sources(GeneticComposer PRIVATE
    "${SOURCE_DIR}/PluginProcessor.cpp" "${SOURCE_DIR}/PluginProcessor.h"
    "${SOURCE_DIR}/ProcessorPlayback.cpp" "${SOURCE_DIR}/ProcessorState.cpp"
    "${SOURCE_DIR}/BankPresetLibrary.h" "${SOURCE_DIR}/TuningState.h"
    "${SOURCE_DIR}/ProcessorMicrotonal.cpp"
    "${SOURCE_DIR}/ProcessorPhraseLayers.cpp" "${SOURCE_DIR}/ProcessorComposition.cpp" "${SOURCE_DIR}/CompositionPlayback.cpp"
    "${SOURCE_DIR}/CompositionPanel.cpp" "${SOURCE_DIR}/CompositionPanel.h"
    "${SOURCE_DIR}/AiMidiProvider.cpp" "${SOURCE_DIR}/AiMidiProvider.h"
    "${SOURCE_DIR}/PluginEditor.cpp" "${SOURCE_DIR}/PluginEditor.h"
    "${SOURCE_DIR}/PianoRoll.cpp" "${SOURCE_DIR}/PianoRoll.h"
    "${SOURCE_DIR}/ComposerGuide.cpp" "${SOURCE_DIR}/ComposerGuide.h"
    "${SOURCE_DIR}/ComposerTheme.cpp" "${SOURCE_DIR}/ComposerTheme.h"
    "${SOURCE_DIR}/ChordComposerPanel.cpp" "${SOURCE_DIR}/ChordComposerPanel.h"
    "${SOURCE_DIR}/MicrotonalChordPanel.cpp" "${SOURCE_DIR}/MicrotonalChordPanel.h"
    "${SOURCE_DIR}/ScaleControls.cpp" "${SOURCE_DIR}/ScaleControls.h"
    "${SOURCE_DIR}/ActivityDisplay.cpp" "${SOURCE_DIR}/ActivityDisplay.h"
    "${SOURCE_DIR}/InterfaceText.cpp" "${SOURCE_DIR}/InterfaceText.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/reverb-core/src/Fdn.cpp")
target_include_directories(GeneticComposer PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/reverb-core/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/dsp-kit/include")
target_compile_definitions(GeneticComposer PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(GeneticComposer PRIVATE composer_engine GeneticComposerResources juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)

if(APPLE)
    foreach(format VST3 AU Standalone)
        # Sign after bundle resources/manifests are generated. This is a local
        # ad-hoc signature; release distribution needs a Developer ID identity.
        add_custom_command(TARGET GeneticComposer_${format} POST_BUILD
            COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:GeneticComposer_${format}>"
            VERBATIM)
    endforeach()
endif()

if(BUILD_TESTING)
    add_executable(plugin_tests)
    set_target_properties(plugin_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugin_tests_artefacts/$<CONFIG>")
    target_sources(plugin_tests PRIVATE tests/PluginTests.cpp tests/WorkflowTests.cpp tests/VisualTelemetryTests.cpp
        tests/BankPresetTests.cpp
        tests/MicrotonalLabTests.cpp
        tests/MicrotonalTests.cpp tests/UsabilityTests.cpp tests/ChordPluginTests.cpp tests/ChordPanelTests.cpp tests/PlaybackArchitectureTests.cpp tests/PhraseLayerPlaybackTests.cpp tests/RenderMusicalExamples.cpp
        tests/ListeningSet.cpp
        tests/RealtimeTests.cpp tests/AllocationGuard.cpp tests/ProcessorRegressionTests.cpp
        tests/CompositionPanelTests.cpp tests/CompositionWorkflowTests.cpp tests/CompositionPlaybackTests.cpp
        tests/AiMidiProviderTests.cpp tests/PluginGoldenTests.cpp)
    target_link_libraries(plugin_tests PRIVATE GeneticComposer GeneticComposerResources juce::juce_audio_utils)
    if(MSVC)
        target_link_options(plugin_tests PRIVATE /STACK:8388608)
    endif()
    target_include_directories(plugin_tests PRIVATE "${SOURCE_DIR}" "${CMAKE_BINARY_DIR}/GeneticComposer_artefacts/JuceLibraryCode"
        "${CMAKE_CURRENT_SOURCE_DIR}/libs/reverb-core/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/libs/dsp-kit/include")
    # Hosts may restore AU state on a 512 KiB worker, unlike the large test/main stack.
    add_executable(host_stack_tests tests/HostStackTests.cpp)
    target_link_libraries(host_stack_tests PRIVATE GeneticComposer GeneticComposerResources)
    target_include_directories(host_stack_tests PRIVATE $<TARGET_PROPERTY:plugin_tests,INCLUDE_DIRECTORIES>)
    target_compile_definitions(host_stack_tests PRIVATE $<TARGET_PROPERTY:plugin_tests,COMPILE_DEFINITIONS>)
    add_test(NAME host_stack COMMAND host_stack_tests)

    add_test(NAME plugin COMMAND plugin_tests plugin)
    add_test(NAME presets COMMAND plugin_tests presets)
    add_test(NAME midi COMMAND plugin_tests midi)
    add_test(NAME playback COMMAND plugin_tests playback)
    add_test(NAME realtime COMMAND plugin_tests realtime)
    add_test(NAME microtonal_lab COMMAND plugin_tests microtonal-lab)
    add_test(NAME composition_workflow COMMAND plugin_tests composition-workflow)
    add_test(NAME composition_playback COMMAND plugin_tests composition-playback)
    add_test(NAME golden_plugin COMMAND plugin_tests golden-plugin "${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
    set_tests_properties(golden_plugin PROPERTIES SKIP_RETURN_CODE 77)
endif()
