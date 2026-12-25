/**
 * Headless screenshot harness.
 *
 * The Standalone build cannot animate in a container with no audio device: with
 * no audio callback, processBlock never runs, the DNA never moves and
 * the visualiser is frozen. This tool drives the processor directly from the
 * message thread while pumping the event loop, so the timers fire and the view
 * animates exactly as it would in a DAW.
 *
 * Usage: RenderShots <output-directory>
 */

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"
#include "Presets.h"

namespace
{
    void setParam (juce::AudioProcessorValueTreeState& apvts, const char* id, float actual)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (actual));
    }

    /** A host playing at 120 BPM, so that the synced states can be shown too. */
    struct FakePlayHead : juce::AudioPlayHead
    {
        double ppq = 0.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (true);
            info.setBpm (120.0);
            info.setPpqPosition (ppq);
            info.setTimeSignature (TimeSignature { 4, 4 });
            return info;
        }
    };

    struct Scenario
    {
        const char* fileName;
        int    page;         // 1 = the fine adjustments are unfolded
        int    width, height;
        double secondsToRun = 3.0;
        const char* presetName = nullptr;
        // Applied after the preset, as {id, value}.
        std::vector<std::pair<const char*, float>> values {};
        bool   hostPlaying = false;
    };

    /** Returns true on success, so callers can turn a write failure into a non-zero exit code. */
    bool renderScenario (const Scenario& scenario, const juce::File& outputDir)
    {
        DNAOrbitAudioProcessor processor;

        constexpr double sampleRate = 48000.0;
        constexpr int blockSize = 512;
        processor.prepareToPlay (sampleRate, blockSize);

        FakePlayHead playHead;
        if (scenario.hostPlaying)
            processor.setPlayHead (&playHead);

        if (scenario.presetName != nullptr)
            dnaorbit::presets::apply (processor.apvts, dnaorbit::presets::named (scenario.presetName));
        for (const auto& [id, value] : scenario.values)
            setParam (processor.apvts, id, value);

        processor.apvts.state.getOrCreateChildWithName (dnaorbit::params::uiStateNodeID, nullptr)
            .setProperty (dnaorbit::params::editorPagePropertyID, scenario.page, nullptr);

        std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditor() };
        editor->setSize (scenario.width, scenario.height);
        editor->setVisible (true);

        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;
        juce::Random random { 1234 };
        double phase = 0.0;

        const int blocks = (int) (scenario.secondsToRun * sampleRate / blockSize);

        for (int i = 0; i < blocks; ++i)
        {
            for (int n = 0; n < blockSize; ++n)
            {
                const float sample = 0.25f * (float) std::sin (phase)
                                   + 0.05f * (random.nextFloat() * 2.0f - 1.0f);
                phase += juce::MathConstants<double>::twoPi * 220.0 / sampleRate;
                buffer.setSample (0, n, sample);
                buffer.setSample (1, n, sample);
            }

            processor.processBlock (buffer, midi);
            playHead.ppq += 2.0 * blockSize / sampleRate;

            // Let the editor's timers run so the history advances.
            juce::MessageManager::getInstance()->runDispatchLoopUntil (8);
        }

        juce::MessageManager::getInstance()->runDispatchLoopUntil (120);

        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), false, 2.0f);
        const auto file = outputDir.getChildFile (scenario.fileName);
        file.deleteFile();

        juce::FileOutputStream stream { file };
        if (! stream.openedOk())
        {
            std::printf ("FAILED to open %s for writing\n", file.getFullPathName().toRawUTF8());
            return false;
        }

        juce::PNGImageFormat png;
        if (! png.writeImageToStream (image, stream))
        {
            std::printf ("FAILED to encode PNG for %s\n", file.getFullPathName().toRawUTF8());
            return false;
        }

        std::printf ("wrote %s\n", file.getFullPathName().toRawUTF8());
        return true;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    const juce::File outputDir = argc > 1 ? juce::File (juce::String (argv[1]))
                                          : juce::File::getCurrentWorkingDirectory();

    if (! outputDir.createDirectory())
    {
        std::printf ("FAILED to create output directory %s\n", outputDir.getFullPathName().toRawUTF8());
        return 1;
    }

    // Sweep any *.png left by a previous run - including one from an older
    // revision of this tool with different scenario file names - so stale
    // output can never be mistaken for this run's result.
    for (const auto& stale : outputDir.findChildFiles (juce::File::findFiles, false, "*.png"))
        stale.deleteFile();

    namespace id = dnaorbit::params;
    const Scenario scenarios[] = {
        { "shot_default.png",         0, 940, 660 },
        { "shot_unfolded.png",        1, 940, 884 },
        { "shot_open.png",            0, 940, 660, 3.0, "本物のDNA", { { id::startPhaseID, 0.0f }, { id::rateID, 0.02f } } },
        { "shot_changed_shape.png",   1, 940, 884, 2.0, "詰まったらせん", { { id::strandAngleID, 180.0f }, { id::handednessID, 1.0f } } },
        { "shot_long_trail.png",      0, 940, 660, 2.0, "鎖に長く残る" },
        { "shot_tunnel.png",          0, 940, 660, 2.0, "トンネルを進む" },
        { "shot_bypass.png",          0, 940, 660, 2.0, nullptr, { { id::softBypassID, 1.0f }, { id::monoPreviewID, 1.0f } } },
        // Sync ON with no host playhead is the "Sync is on but inert" state:
        // the editor must say that the Rate knob is still in charge.
        { "shot_sync_no_tempo.png",   0, 940, 660, 2.0, nullptr, { { id::syncID, 1.0f } } },
        { "shot_host_lock.png",       1, 940, 884, 2.0, "1小節で1巻き", {}, true },
        // The limits of the window. A layout regression shows up here first.
        { "shot_min.png",             0, 780, 540, 2.0 },
        { "shot_unfolded_min.png",    1, 780, 700, 2.0 },
        { "shot_max.png",             0, 1600, 1200, 2.0 },
        { "shot_unfolded_max.png",    1, 1600, 1200, 2.0 },
    };

    bool allOk = true;
    for (const auto& scenario : scenarios)
        allOk = renderScenario (scenario, outputDir) && allOk;

    return allOk ? 0 : 1;
}
