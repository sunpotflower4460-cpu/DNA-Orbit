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
                const float before = get (p, params::mixID);
                auto* mix = p.apvts.getParameter (params::mixID);
                mix->beginChangeGesture();
                for (const float value : { 0.5f, 0.6f, 0.9f })
                    mix->setValueNotifyingHost (value);
                mix->endChangeGesture();

                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::mixID), before, 1.0e-3f);
                expect (! p.edits.canUndo());
                p.edits.redo();
                expectWithinAbsoluteError (get (p, params::mixID), 90.0f, 1.0e-3f);
                expect (! p.edits.canRedo());
            }

            beginTest ("Automation is neither recorded nor allowed to clear the redo history");
            {
                DNAOrbitAudioProcessor p;
                edit (p, params::mixID, 0.9f);
                automate (p, params::radiusID, 0.1f);
                p.apvts.copyState(); // what APVTS's timer does
                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::radiusID), 10.0f, 1.0e-3f, "Undo must leave automation alone");
                automate (p, params::radiusID, 0.2f);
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
                const float radius = get (p, params::radiusID), depth = get (p, params::depthID);
                {
                    const EditHistory::ScopedStep step (&p.edits);
                    edit (p, params::radiusID, 0.1f);
                    edit (p, params::depthID, 0.2f);
                }
                p.edits.undo();
                expectWithinAbsoluteError (get (p, params::radiusID), radius, 1.0e-3f);
                expectWithinAbsoluteError (get (p, params::depthID), depth, 1.0e-3f);
                expect (! p.edits.canUndo());
            }

            beginTest ("A gesture that ends where it began leaves no step");
            {
                DNAOrbitAudioProcessor p;
                auto* mix = p.apvts.getParameter (params::mixID);
                edit (p, params::mixID, mix->getValue());
                expect (! p.edits.canUndo());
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
                presets::apply (p.apvts, presets::presets[8], &p.edits);
                p.edits.undo();
                p.removeListener (&counter);
                expectGreaterThan (counter.changes, 4);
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
