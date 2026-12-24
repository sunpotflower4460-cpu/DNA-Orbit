#include <juce_core/juce_core.h>
#include <atomic>
#include <thread>
#include "ui/ParamSlider.h"
#include "AbCompare.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"

using namespace dnaorbit;

namespace
{
    struct TestPlayHead : juce::AudioPlayHead
    {
        PositionInfo info;
        juce::Optional<PositionInfo> getPosition() const override { return info; }
    };

    void set (DNAOrbitAudioProcessor& processor, const char* id, float value)
    {
        auto* p = processor.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }

    float get (DNAOrbitAudioProcessor& processor, const char* id)
    {
        return processor.apvts.getRawParameterValue (id)->load();
    }

    void runBlocks (DNAOrbitAudioProcessor& processor, juce::AudioBuffer<float>& buffer, int count)
    {
        juce::MidiBuffer midi;
        for (int block = 0; block < count; ++block)
        {
            for (int n = 0; n < buffer.getNumSamples(); ++n)
            {
                buffer.setSample (0, n, 0.3f * std::sin ((float) n * 0.0654498f));
                buffer.setSample (1, n, 0.1f * std::sin ((float) n * 0.1308997f));
            }
            processor.processBlock (buffer, midi);
        }
    }

    class ProcessorBehaviourTests : public juce::UnitTest
    {
    public:
        ProcessorBehaviourTests() : juce::UnitTest ("ProcessorBehaviour", "DNAOrbit") {}

        void runTest() override
        {
            beginTest ("The host's bypass is the plugin's own Soft Bypass");
            {
                DNAOrbitAudioProcessor processor;
                expect (processor.getBypassParameter() != nullptr
                        && processor.getBypassParameter() == processor.apvts.getParameter (params::softBypassID));
            }

            beginTest ("Mono Preview is heard live but never rendered offline");
            {
                for (const bool offline : { false, true })
                {
                    DNAOrbitAudioProcessor processor;
                    processor.setNonRealtime (offline);
                    set (processor, params::monoPreviewID, 1.0f);
                    processor.prepareToPlay (48000.0, 480);
                    juce::AudioBuffer<float> buffer (2, 480);
                    runBlocks (processor, buffer, 20);
                    float difference = 0.0f;
                    for (int n = 0; n < 480; ++n)
                        difference = juce::jmax (difference, std::abs (buffer.getSample (0, n) - buffer.getSample (1, n)));
                    expect (offline ? difference > 0.05f : difference < 1.0e-6f, juce::String (difference));
                }
            }

            beginTest ("Tempo Sync uses the bar length of the song's time signature");
            {
                DNAOrbitAudioProcessor processor;
                TestPlayHead playHead;
                playHead.info.setBpm (120.0);
                playHead.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 3, 4 });
                processor.setPlayHead (&playHead);
                set (processor, params::syncID, 1.0f);
                set (processor, params::divisionID, 2.0f); // 1 bar
                processor.prepareToPlay (48000.0, 480);
                juce::AudioBuffer<float> buffer (2, 480);
                runBlocks (processor, buffer, 1);
                expectWithinAbsoluteError (processor.getEffectiveRateHzForUi(), 1.0f / 1.5f, 1.0e-4f);
                expect (processor.getRateSourceForUi() == DNAOrbitAudioProcessor::RateSource::syncedToHost);

                // Host Lock is the other half of the same rule.
                playHead.info.setIsPlaying (true);
                playHead.info.setPpqPosition (0.0);
                set (processor, params::phaseModeID, 2.0f);
                runBlocks (processor, buffer, 1);
                expectWithinAbsoluteError (processor.getEffectiveRateHzForUi(), 1.0f / 1.5f, 1.0e-4f);
                expect (processor.getRateSourceForUi() == DNAOrbitAudioProcessor::RateSource::lockedToHost);
                processor.setPlayHead (nullptr);
            }

            beginTest ("reset() leaves no tail behind");
            {
                DNAOrbitAudioProcessor processor;
                processor.prepareToPlay (48000.0, 480);
                juce::AudioBuffer<float> buffer (2, 480);
                runBlocks (processor, buffer, 20);
                processor.reset();
                buffer.clear();
                juce::MidiBuffer midi;
                processor.processBlock (buffer, midi);
                expectEquals (buffer.getMagnitude (0, 480), 0.0f);
            }

            beginTest ("A/B swaps the sound, keeps the listening tools, and survives a save");
            {
                DNAOrbitAudioProcessor processor;
                auto& apvts = processor.apvts;
                presets::apply (apvts, presets::presets[0]);
                const float radiusA = get (processor, params::radiusID);

                ab::toggle (apvts, &processor.edits);
                expectEquals (ab::activeSlot (apvts), 1);
                expectWithinAbsoluteError (get (processor, params::radiusID), radiusA, 1.0e-3f, "B starts as a copy of A");

                set (processor, params::radiusID, 12.0f);
                set (processor, params::softBypassID, 1.0f);
                presets::apply (apvts, presets::presets[4]);
                set (processor, params::softBypassID, 1.0f);
                ab::toggle (apvts, &processor.edits);
                expectEquals (ab::activeSlot (apvts), 0);
                expect (presets::matchesCurrentState (apvts, presets::presets[0]), "A must come back unchanged");
                expectEquals (presetName (apvts), juce::String (juce::CharPointer_UTF8 (presets::presets[0].name)));
                expect (get (processor, params::softBypassID) > 0.5f, "Bypass must not be switched by A/B");
                expect (! processor.edits.canUndo(), "Undo must not reach across a switch");

                juce::MemoryBlock saved;
                processor.getStateInformation (saved);
                DNAOrbitAudioProcessor restored;
                restored.setStateInformation (saved.getData(), (int) saved.getSize());
                ab::toggle (restored.apvts, &restored.edits);
                expect (presets::matchesCurrentState (restored.apvts, presets::presets[4]), "B must be saved with the project");
            }

            beginTest ("Copying to the other slot makes both identical");
            {
                DNAOrbitAudioProcessor processor;
                set (processor, params::mixID, 77.0f);
                ab::copyActiveToOther (processor.apvts);
                set (processor, params::mixID, 10.0f);
                ab::toggle (processor.apvts);
                expectWithinAbsoluteError (get (processor, params::mixID), 77.0f, 0.01f);
            }

            beginTest ("Applying a preset is one undo step, including its name");
            {
                DNAOrbitAudioProcessor processor;
                presets::apply (processor.apvts, presets::presets[0], &processor.edits);
                presets::apply (processor.apvts, presets::presets[5], &processor.edits);
                expect (presets::matchesCurrentState (processor.apvts, presets::presets[5]));
                processor.edits.undo();
                expect (presets::matchesCurrentState (processor.apvts, presets::presets[0]));
                expectEquals (presetName (processor.apvts), juce::String (juce::CharPointer_UTF8 (presets::presets[0].name)));
                processor.edits.redo();
                expect (presets::matchesCurrentState (processor.apvts, presets::presets[5]));
            }

            beginTest ("A preset counts as modified by a small Rate change, but not by bypassing");
            {
                DNAOrbitAudioProcessor processor;
                const auto& preset = presets::presets[2]; // 0.09 Hz
                presets::apply (processor.apvts, preset);
                set (processor, params::softBypassID, 1.0f);
                set (processor, params::monoPreviewID, 1.0f);
                expect (presets::matchesCurrentState (processor.apvts, preset));
                set (processor, params::rateID, preset.rateHz + 0.02f);
                expect (! presets::matchesCurrentState (processor.apvts, preset));
            }

            beginTest ("Loading a project from before Stereo Preserve leaves nothing to undo");
            {
                DNAOrbitAudioProcessor processor;
                auto xml = processor.apvts.copyState().createXml();
                xml->removeAttribute (params::schemaVersionPropertyID);
                for (const char* id : { params::stereoPreserveID, params::bassAnchorHzID })
                    xml->removeChildElement (xml->getChildByAttribute ("id", id), true);
                juce::MemoryBlock legacy;
                juce::AudioProcessor::copyXmlToBinary (*xml, legacy);

                DNAOrbitAudioProcessor loaded;
                loaded.setStateInformation (legacy.getData(), (int) legacy.getSize());
                expect (! loaded.edits.canUndo());
                expectWithinAbsoluteError (get (loaded, params::stereoPreserveID), 0.0f, 1.0e-4f);
                expectWithinAbsoluteError (get (loaded, params::bassAnchorHzID), 20.0f, 1.0e-3f);
            }

            beginTest ("The editor opens at its default size, and reopens at the size and tab it was left at");
            {
                DNAOrbitAudioProcessor processor;
                {
                    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
                    expectEquals (editor->getWidth(), DNAOrbitAudioProcessorEditor::defaultWidth);
                    expectEquals (editor->getHeight(), DNAOrbitAudioProcessorEditor::defaultHeight);
                    editor->setSize (1200, 800);
                }
                auto ui = processor.apvts.state.getChildWithName (params::uiStateNodeID);
                ui.setProperty (params::editorPagePropertyID, 1, nullptr);

                juce::MemoryBlock saved;
                processor.getStateInformation (saved);
                DNAOrbitAudioProcessor reopened;
                reopened.setStateInformation (saved.getData(), (int) saved.getSize());
                const std::unique_ptr<juce::AudioProcessorEditor> editor { reopened.createEditor() };
                expectEquals (editor->getWidth(), 1200);
                expectEquals (editor->getHeight(), 800);
                expectEquals ((int) reopened.apvts.state.getChildWithName (params::uiStateNodeID)
                                  .getProperty (params::editorPagePropertyID), 1);
            }

            beginTest ("Tempo Sync keeps up beyond the Rate knob's own maximum");
            {
                // 1/8 bar at 140 BPM in 4/4 is 4.667 Hz; the knob ends at 4.
                expectWithinAbsoluteError (params::syncedRateHz (140.0, 5), 140.0 / 60.0 / 0.5, 1.0e-6);
            }

            beginTest ("A small step always moves a knob, even at the bottom of a skewed range");
            {
                DNAOrbitAudioProcessor processor;
                for (const char* id : { params::rateID, params::bassAnchorHzID })
                {
                    auto* p = processor.apvts.getParameter (id);
                    p->setValueNotifyingHost (0.0f);
                    expectGreaterThan (ui::steppedValue (*p, 0.001f), 0.0f, id);
                }
            }

            beginTest ("Saving and loading on another thread while the editor is in use is safe");
            {
                DNAOrbitAudioProcessor processor;
                const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
                std::atomic<bool> done { false };
                std::thread host ([&]
                {
                    while (! done)
                    {
                        juce::MemoryBlock saved;
                        processor.getStateInformation (saved);
                        processor.setStateInformation (saved.getData(), (int) saved.getSize());
                    }
                });
                for (int i = 0; i < 300; ++i)
                {
                    editor->setSize (900 + i % 50, 700);
                    // Dragging a knob must not wait for the host's thread.
                    auto* mix = processor.apvts.getParameter (params::mixID);
                    mix->beginChangeGesture();
                    mix->setValueNotifyingHost ((float) (i % 100) / 100.0f);
                    mix->endChangeGesture();
                    if (i % 20 == 0)
                    {
                        const juce::ScopedLock lock (processor.stateLock);
                        ab::toggle (processor.apvts, &processor.edits);
                    }
                }
                done = true;
                host.join();
                expectEquals (editor->getHeight(), 700);
            }

            beginTest ("Every displayed value can be typed back in");
            {
                DNAOrbitAudioProcessor processor;
                for (auto* parameter : processor.getParameters())
                {
                    auto* p = dynamic_cast<juce::RangedAudioParameter*> (parameter);
                    for (const float normalised : { 0.0f, 0.13f, 0.5f, 0.87f, 1.0f })
                    {
                        const float value = p->convertFrom0to1 (normalised);
                        const float back = p->convertFrom0to1 (p->getValueForText (p->getText (p->convertTo0to1 (value), 0)));
                        expectWithinAbsoluteError (p->convertTo0to1 (back), p->convertTo0to1 (value), 0.01f,
                                                   p->paramID + " at " + juce::String (value));
                    }
                }
            }
        }

    private:
        static juce::String presetName (juce::AudioProcessorValueTreeState& apvts)
        {
            return apvts.state.getChildWithName (params::uiStateNodeID).getProperty (params::presetNamePropertyID).toString();
        }
    };

    static ProcessorBehaviourTests processorBehaviourTests;
}
