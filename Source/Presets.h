#pragma once

#include <cmath>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "EditHistory.h"
#include "Parameters.h"

/**
 * Factory presets. A preset names the parameters it wants away from their
 * defaults, and applying one sets all the others back to theirs, so the result
 * never depends on what was there before - except for the two listening tools,
 * which it switches off.
 *
 * Kept independent of PluginEditor so it can be unit-tested without a GUI.
 */
namespace dnaorbit::presets
{
    struct Preset
    {
        const char* category; // UTF-8, like name; presets of a category are contiguous.
        const char* name;     // UTF-8; wrap with dnaorbit::ui::jp() before display.
        std::vector<std::pair<const char*, float>> values;
    };

    // The two that follow the song fall back to their rate where there is no
    // host tempo; it matches their division at 120 BPM.
    inline const Preset presets[] = {
        { "本物の形のまま", "本物のDNA", {} },
        { "本物の形のまま", "ゆっくり通り抜ける", { { params::rateID, 0.2f } } },
        { "本物の形のまま", "速く通り抜ける",     { { params::rateID, 0.5f } } },
        { "本物の形のまま", "小さく近いDNA",      { { params::sizeID, 0.5f }, { params::rateID, 0.4f } } },
        { "本物の形のまま", "大きく包むDNA",      { { params::sizeID, 2.0f }, { params::trailID, 0.8f } } },
        { "本物の形のまま", "鎖に長く残る",       { { params::trailID, 6.0f } } },
        { "本物の形のまま", "トンネルを進む",     { { params::orientationID, 1.0f } } },
        { "曲に合わせる", "1小節で1巻き", { { params::rateID, 0.5f }, { params::syncID, 1.0f }, { params::phaseModeID, 2.0f }, { params::divisionID, 2.0f } } },
        { "曲に合わせる", "2小節で1巻き", { { params::rateID, 0.25f }, { params::syncID, 1.0f }, { params::phaseModeID, 2.0f }, { params::divisionID, 1.0f } } },
        { "形を変える", "左右対称のらせん", { { params::strandAngleID, 180.0f } } },
        { "形を変える", "左巻きのらせん",   { { params::handednessID, 1.0f } } },
        { "形を変える", "詰まったらせん",   { { params::pairsPerTurnID, 8.0f }, { params::riseID, 2.2f } } },
        { "形を変える", "伸びたらせん",     { { params::pairsPerTurnID, 12.0f }, { params::riseID, 4.6f } } },
    };

    inline constexpr int numPresets = (int) (sizeof (presets) / sizeof (presets[0]));

    /** Index of the preset with this UTF-8 name, or -1. Names are what projects store, so never rename one lightly. */
    inline int indexOf (const juce::String& name)
    {
        for (int i = 0; i < numPresets; ++i)
            if (name == juce::String (juce::CharPointer_UTF8 (presets[i].name)))
                return i;
        return -1;
    }

    inline const Preset& named (const char* utf8Name)
    {
        const int index = indexOf (juce::String (juce::CharPointer_UTF8 (utf8Name)));
        jassert (index >= 0);
        return presets[juce::jmax (0, index)];
    }

    /** Where the preset puts a parameter, normalised. */
    inline float valueFor (const Preset& preset, const juce::RangedAudioParameter& parameter)
    {
        for (const auto& [id, value] : preset.values)
            if (parameter.paramID == id)
                return parameter.convertTo0to1 (value);
        return parameter.getDefaultValue();
    }

    /**
     * With a history, the whole preset - its name included - is one undo step.
     * Every changed parameter is announced to the host as an edit, like a knob
     * movement, so that touch/latch automation records it.
     */
    inline void apply (juce::AudioProcessorValueTreeState& apvts, const Preset& preset,
                       EditHistory* history = nullptr)
    {
        const EditHistory::ScopedStep step (history);

        for (auto* candidate : apvts.processor.getParameters())
            if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (candidate))
                setAsEdit (*parameter, valueFor (preset, *parameter));

        // Part of the same step, so undoing the preset also undoes its name.
        EditHistory::setPresetName (apvts, juce::String (juce::CharPointer_UTF8 (preset.name)), history);
    }

    /**
     * True if everything sits where the preset puts it. Drives "Modified".
     * Compared on the normalised scale, so the tolerance means the same for
     * every parameter. Bypassing to compare is not a modification of the sound.
     */
    inline bool matchesCurrentState (const juce::AudioProcessorValueTreeState& apvts, const Preset& preset)
    {
        for (auto* candidate : apvts.processor.getParameters())
            if (const auto* parameter = dynamic_cast<const juce::RangedAudioParameter*> (candidate))
                if (parameter->paramID != params::softBypassID && parameter->paramID != params::monoPreviewID
                    && std::abs (parameter->getValue() - valueFor (preset, *parameter)) > 1.0e-3f)
                    return false;
        return true;
    }
}

/** What is known about real DNA, and getting back to it. */
namespace dnaorbit::realdna
{
    inline bool isReal (const juce::AudioProcessorValueTreeState& apvts)
    {
        for (const auto* id : params::measuredIDs)
        {
            const auto* parameter = apvts.getParameter (id);
            if (std::abs (parameter->getValue() - parameter->getDefaultValue()) > 1.0e-4f)
                return false;
        }
        return true;
    }

    /** One undo step. Size, speed and everything else without a right answer stay as they are. */
    inline void restore (juce::AudioProcessorValueTreeState& apvts, EditHistory* history = nullptr)
    {
        const EditHistory::ScopedStep step (history);
        for (const auto* id : params::measuredIDs)
            if (auto* parameter = apvts.getParameter (id))
                setAsEdit (*parameter, parameter->getDefaultValue());
    }
}
