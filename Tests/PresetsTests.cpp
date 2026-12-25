#include <juce_core/juce_core.h>
#include "PluginProcessor.h"
#include "Presets.h"

namespace
{
    class PresetsTests : public juce::UnitTest
    {
    public:
        PresetsTests() : juce::UnitTest ("Presets", "DNAOrbit") {}

        void runTest() override
        {
            beginTest ("Every factory preset sets all parameters deterministically, regardless of prior state");
            {
                for (int i = 0; i < dnaorbit::presets::numPresets; ++i)
                {
                    const auto& preset = dnaorbit::presets::presets[i];

                    // Start from two wildly different prior states, so a
                    // "deterministic" preset must land in the same place from
                    // either one - this is the whole point of Phase 1's
                    // rewrite (the old preset table left sync/division/
                    // output/autoGain untouched, so the result depended on
                    // whatever the user had before).
                    DNAOrbitAudioProcessor processorA;
                    DNAOrbitAudioProcessor processorB;

                    float value = 0.9f;
                    for (auto* parameter : processorB.getParameters())
                    {
                        parameter->setValueNotifyingHost (value);
                        value = std::fmod (value + 0.41f, 1.0f);
                    }

                    dnaorbit::presets::apply (processorA.apvts, preset);
                    dnaorbit::presets::apply (processorB.apvts, preset);

                    for (int k = 0; k < processorA.getParameters().size(); ++k)
                        expectWithinAbsoluteError (processorA.getParameters()[k]->getValue(), processorB.getParameters()[k]->getValue(),
                                                   1.0e-6f, processorA.getParameters()[k]->getName (30));
                }
            }

            beginTest ("Preset values are in range, and the ones called real leave the measured values alone");
            {
                for (const auto& preset : dnaorbit::presets::presets)
                {
                    DNAOrbitAudioProcessor processor;
                    for (const auto& [id, value] : preset.values)
                    {
                        const auto* parameter = processor.apvts.getParameter (id);
                        expect (parameter != nullptr, id);
                        if (parameter != nullptr)
                            expectWithinAbsoluteError (parameter->convertFrom0to1 (parameter->convertTo0to1 (value)), value, 0.006f, id);
                    }
                    dnaorbit::presets::apply (processor.apvts, preset);
                    const bool shouldBeReal = juce::String (juce::CharPointer_UTF8 (preset.category))
                                           != juce::String (juce::CharPointer_UTF8 ("形を変える"));
                    expect (dnaorbit::realdna::isReal (processor.apvts) == shouldBeReal, preset.name);
                }
            }

            beginTest ("matchesCurrentState is true immediately after applying a preset");
            {
                DNAOrbitAudioProcessor processor;

                for (int i = 0; i < dnaorbit::presets::numPresets; ++i)
                {
                    const auto& preset = dnaorbit::presets::presets[i];
                    dnaorbit::presets::apply (processor.apvts, preset);

                    expect (dnaorbit::presets::matchesCurrentState (processor.apvts, preset),
                            juce::String ("Preset ") + preset.name + " must match its own state right after being applied");
                }
            }

            beginTest ("matchesCurrentState goes false once a parameter is nudged, and Revert restores it");
            {
                DNAOrbitAudioProcessor processor;
                const auto& preset = dnaorbit::presets::presets[0];
                dnaorbit::presets::apply (processor.apvts, preset);
                expect (dnaorbit::presets::matchesCurrentState (processor.apvts, preset));

                // Nudge a knob far enough that it cannot be mistaken for float round-off.
                processor.apvts.getParameter (dnaorbit::params::trailID)->setValueNotifyingHost (0.99f);
                expect (! dnaorbit::presets::matchesCurrentState (processor.apvts, preset),
                        "Nudging a parameter away from the preset must be detected as modified");

                // Revert = re-applying the same preset.
                dnaorbit::presets::apply (processor.apvts, preset);
                expect (dnaorbit::presets::matchesCurrentState (processor.apvts, preset),
                        "Re-applying the preset (Revert) must restore the matched state");
            }
        }
    };

    static PresetsTests presetsTests;
}
