#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <cstdio>

/**
 * Runs the test classes named on the command line, or all of them. With
 * --check-names it only checks that the names given are all there are, so that
 * a class missing from CMakeLists.txt cannot go unnoticed.
 */
int main (int argc, char** argv)
{
    // Gives the tests that open the editor a message manager, and shuts JUCE's
    // singletons down in order at the end, so that leak detectors stay quiet.
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;

    juce::StringArray names;
    for (int i = 1; i < argc; ++i)
        names.addIfNotAlreadyThere (argv[i]);
    const bool onlyCheckNames = names.contains ("--check-names");
    names.removeString ("--check-names");

    juce::Array<juce::UnitTest*> tests;
    for (auto* test : juce::UnitTest::getAllTests())
        if (names.isEmpty() || names.contains (test->getName()))
            tests.add (test);

    const int expected = onlyCheckNames || names.isEmpty() ? juce::UnitTest::getAllTests().size() : names.size();
    if (tests.isEmpty() || tests.size() != expected || (! names.isEmpty() && names.size() != tests.size()))
    {
        std::printf ("The names given do not match the test classes there are.\n");
        return 1;
    }
    if (onlyCheckNames)
        return 0;

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTests (tests);

    int numFailures = 0;
    int numTests = runner.getNumResults();

    for (int i = 0; i < numTests; ++i)
    {
        const auto* result = runner.getResult (i);
        numFailures += result->failures;
    }

    std::printf ("\n=== DNA Orbit test summary: %d suite(s) run, %d failure(s) ===\n", numTests, numFailures);

    return numFailures == 0 ? 0 : 1;
}
