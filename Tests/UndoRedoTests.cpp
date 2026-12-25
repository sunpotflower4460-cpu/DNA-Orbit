#include <juce_core/juce_core.h>
#include "PluginProcessor.h"
#include "AbCompare.h"
#include "Presets.h"

using namespace dnaorbit;

namespace
{
    class UndoRedoTests : public juce::UnitTest
    {
    public:
        UndoRedoTests() : juce::UnitTest ("UndoRedo", "DNAOrbit") {}

        void runTest() override
        {
            beginTest ("One gesture is one step, however many values it passes through");
            {
                DNAOrbitAudioProcessor p;
                const float before = get (p, params::outputID);
                auto* output = p.apvts.getParameter (params::outputID);
                output->beginChangeGesture();
                for (const float value : { 0.5f, 0.6f, 0.9f })
                    output->setValueNotifyingHost (value);
                output->endChangeGesture();

                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::outputID), before, 1.0e-3f);
                expect (! p.edits.canUndo());
                p.edits.redo();
                expectWithinAbsoluteError (get (p, params::outputID), 4.2f, 1.0e-2f);
                expect (! p.edits.canRedo());
            }

            beginTest ("Automation is neither recorded nor allowed to clear the redo history");
            {
                DNAOrbitAudioProcessor p;
                edit (p, params::outputID, 0.9f);
                automate (p, params::headAmountID, 0.1f);
                p.apvts.copyState(); // what APVTS's timer does
                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::headAmountID), 10.0f, 1.0e-2f, "Undo must leave automation alone");
                automate (p, params::headAmountID, 0.2f);
                p.apvts.copyState();
                expect (p.edits.canRedo());
            }

            beginTest ("Edits right after one another stay separate, except repeats on one knob");
            {
                DNAOrbitAudioProcessor p;
                presets::apply (p.apvts, presets::presets[0], &p.edits);
                const float presetRate = get (p, params::rateID);
                edit (p, params::rateID, 0.5f);
                edit (p, params::rateID, 0.6f); // e.g. two wheel notches
                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::rateID), presetRate, 1.0e-4f);
                expect (presets::matchesCurrentState (p.apvts, presets::presets[0]), "The preset itself is another step");

                edit (p, params::softBypassID, 1.0f);
                edit (p, params::softBypassID, 0.0f);
                p.edits.undo();
                expectEquals (get (p, params::softBypassID), 1.0f, "Switches never merge");
            }

            beginTest ("Overlapping gestures and ScopedSteps form one step");
            {
                DNAOrbitAudioProcessor p;
                const float size = get (p, params::sizeID), trail = get (p, params::trailID);
                {
                    const EditHistory::ScopedStep step (&p.edits);
                    edit (p, params::sizeID, 0.1f);
                    edit (p, params::trailID, 0.2f);
                }
                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::sizeID), size, 1.0e-3f);
                expectWithinAbsoluteError (get (p, params::trailID), trail, 1.0e-3f);
                expect (! p.edits.canUndo());
            }

            beginTest ("A gesture that ends where it began leaves no step");
            {
                DNAOrbitAudioProcessor p;
                auto* output = p.apvts.getParameter (params::outputID);
                edit (p, params::outputID, output->getValue());
                expect (! p.edits.canUndo());
            }

            beginTest ("Going back to the real values is one step, and touches nothing else");
            {
                DNAOrbitAudioProcessor p;
                edit (p, params::sizeID, 0.8f);
                edit (p, params::strandAngleID, 1.0f);
                edit (p, params::handednessID, 1.0f);
                edit (p, params::strandSpeedID, 0.1f);
                expect (! realdna::isReal (p.apvts));
                const float size = get (p, params::sizeID);

                realdna::restore (p.apvts, &p.edits);
                expect (realdna::isReal (p.apvts));
                expectEquals (get (p, params::strandAngleID), 144.0f);
                expectEquals (get (p, params::sizeID), size);

                p.edits.undo();
                expectEquals (get (p, params::strandAngleID), 180.0f);
                expectEquals (get (p, params::handednessID), 1.0f);
                expectEquals (get (p, params::sizeID), size);
            }

            beginTest ("A preset announces every change to the host as an edit");
            {
                struct Counter : juce::AudioProcessorListener
                {
                    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { bare += open == 0 ? 1 : 0; ++changes; }
                    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
                    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++open; }
                    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { --open; }
                    int open = 0, changes = 0, bare = 0;
                };
                DNAOrbitAudioProcessor p;
                Counter counter;
                p.addListener (&counter);
                presets::apply (p.apvts, presets::presets[7], &p.edits);
                p.edits.undo();
                p.removeListener (&counter);
                expectGreaterThan (counter.changes, 5);
                expectEquals (counter.bare, 0);
                expectEquals (counter.open, 0);
            }
        }

    private:
        static float get (DNAOrbitAudioProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }

        static void automate (DNAOrbitAudioProcessor& p, const char* id, float normalised)
        {
            p.apvts.getParameter (id)->setValueNotifyingHost (normalised);
        }

        static void edit (DNAOrbitAudioProcessor& p, const char* id, float normalised)
        {
            auto* parameter = p.apvts.getParameter (id);
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (normalised);
            parameter->endChangeGesture();
        }
    };

    static UndoRedoTests undoRedoTests;
}
