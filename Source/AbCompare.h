#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

/**
 * A/B comparison: two complete settings, one audible, the other stored.
 *
 * The stored slot lives in the uiState node of the plugin state, so it is
 * saved with the project without being automatable or audible by itself.
 * Soft Bypass and Mono Preview are not part of a slot: they are listening
 * tools, and flipping one behind the user's back would ruin the comparison.
 *
 * Kept independent of PluginEditor so it can be unit-tested without a GUI.
 */
namespace dnaorbit::ab
{
    inline constexpr const char* nodeID = "abCompare";
    inline constexpr const char* activePropertyID = "active";
    inline constexpr const char* storedNodeID = "stored";

    inline juce::ValueTree node (juce::AudioProcessorValueTreeState& apvts)
    {
        return apvts.state.getOrCreateChildWithName (params::uiStateNodeID, nullptr)
                          .getOrCreateChildWithName (nodeID, nullptr);
    }

    /** 0 = A, 1 = B. */
    inline int activeSlot (juce::AudioProcessorValueTreeState& apvts)
    {
        return (int) node (apvts).getProperty (activePropertyID, 0) == 1 ? 1 : 0;
    }

    template <typename Callback>
    void forEachComparedParameter (juce::AudioProcessor& processor, Callback&& callback)
    {
        for (auto* parameter : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                if (ranged->paramID != params::softBypassID && ranged->paramID != params::monoPreviewID)
                    callback (*ranged);
    }

    /** Every compared parameter, plus the name of the preset it came from. */
    inline juce::ValueTree captureCurrent (juce::AudioProcessorValueTreeState& apvts)
    {
        juce::ValueTree stored { storedNodeID };
        forEachComparedParameter (apvts.processor, [&] (juce::RangedAudioParameter& p)
        {
            stored.setProperty (p.paramID, p.convertFrom0to1 (p.getValue()), nullptr);
        });
        stored.setProperty (params::presetNamePropertyID,
                            node (apvts).getParent().getProperty (params::presetNamePropertyID, juce::String()), nullptr);
        return stored;
    }

    inline void store (juce::AudioProcessorValueTreeState& apvts, const juce::ValueTree& captured)
    {
        auto ab = node (apvts);
        ab.removeChild (ab.getChildWithName (storedNodeID), nullptr);
        ab.appendChild (captured, nullptr);
    }

    /** Makes the inactive slot identical to what is audible now. */
    inline void copyActiveToOther (juce::AudioProcessorValueTreeState& apvts)
    {
        store (apvts, captureCurrent (apvts));
    }

    /**
     * Swaps the audible settings with the stored slot. The first ever switch has
     * nothing stored yet, so B starts out as a copy of A.
     *
     * Not undoable, and it clears the undo history: a step recorded while A was
     * audible would otherwise be "undone" onto B. Switching back is the undo.
     */
    inline void toggle (juce::AudioProcessorValueTreeState& apvts, juce::UndoManager* undoManager = nullptr)
    {
        auto ab = node (apvts);
        const auto incoming = ab.getChildWithName (storedNodeID).createCopy();
        store (apvts, captureCurrent (apvts));
        ab.setProperty (activePropertyID, 1 - activeSlot (apvts), nullptr);

        if (! incoming.isValid())
            return;

        forEachComparedParameter (apvts.processor, [&] (juce::RangedAudioParameter& p)
        {
            if (! incoming.hasProperty (p.paramID))
                return;

            const float value = p.convertTo0to1 ((float) incoming.getProperty (p.paramID));
            if (! juce::approximatelyEqual (value, p.getValue()))
            {
                p.beginChangeGesture();
                p.setValueNotifyingHost (value);
                p.endChangeGesture();
            }
        });

        ab.getParent().setProperty (params::presetNamePropertyID,
                                    incoming.getProperty (params::presetNamePropertyID, juce::String()), nullptr);

        // Parameter changes reach the tree (and the undo history) only when
        // flushed, which copyState() does, so flush before clearing.
        apvts.copyState();
        if (undoManager != nullptr)
            undoManager->clearUndoHistory();
    }
}
