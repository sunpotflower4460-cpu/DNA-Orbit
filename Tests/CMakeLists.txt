# DNA Orbit test suite. Reuses the already-compiled PluginProcessor / HelixEngine
# object code from the main DNAOrbit "shared code" target so PluginProcessor's
# JucePlugin_* macros never need to be redefined here.

add_executable(DNAOrbitTests
    TestMain.cpp
    DnaGeometryTests.cpp
    PropagationTests.cpp
    EngineTests.cpp
    PresetsTests.cpp
    StateTests.cpp
    UndoRedoTests.cpp
    ProcessorBehaviourTests.cpp
)

target_include_directories(DNAOrbitTests PRIVATE ${CMAKE_SOURCE_DIR}/Source)

if (DNA_ORBIT_WARNINGS_AS_ERRORS AND NOT MSVC)
    # Per-file, not target-wide: DNAOrbitTests also compiles JUCE's own
    # module .cpp files directly (JUCE's per-consumer module system, not a
    # prebuilt static lib - see the build log), and this project does not
    # control JUCE's own warnings.
    set_source_files_properties(
        TestMain.cpp DnaGeometryTests.cpp PropagationTests.cpp EngineTests.cpp
        PresetsTests.cpp StateTests.cpp UndoRedoTests.cpp ProcessorBehaviourTests.cpp
        PROPERTIES COMPILE_OPTIONS "-Werror")
endif()

target_link_libraries(DNAOrbitTests PRIVATE
    DNAOrbit
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# One CTest entry per test class, so that they can run side by side (ctest -j).
set(DNA_ORBIT_TEST_CLASSES DnaGeometry EngineRobustness EngineChanges EngineTransport EngineOutput
    Presets ProcessorBehaviour Propagation State UndoRedo)
foreach(test_class IN LISTS DNA_ORBIT_TEST_CLASSES)
    add_test(NAME DNAOrbit.${test_class} COMMAND DNAOrbitTests ${test_class})
    set_tests_properties(DNAOrbit.${test_class} PROPERTIES TIMEOUT 1200)
endforeach()
add_test(NAME DNAOrbit.AllClassesListed COMMAND DNAOrbitTests --check-names ${DNA_ORBIT_TEST_CLASSES})
