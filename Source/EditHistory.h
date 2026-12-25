#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <vector>
#include "Parameters.h"

namespace dnaorbit
{
    /** Sets a parameter the way a knob does, so that hosts can record it. Does nothing if it is there already. */
    inline void setAsEdit (juce::RangedAudioParameter& parameter, float normalised)
    {
        if (juce::approximatelyEqual (normalised, parameter.getValue()))
            return;
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost (normalised);
        parameter.endChangeGesture();
    }

    /**
     * Undo/redo of what the user did - and of nothing else.
     *
     * Every edit made in the editor is bracketed by a change gesture, which
     * hosts never send for automation. Recording gestures therefore separates
     * the two exactly. (APVTS's own UndoManager support cannot: it records
     * every value change whatever its origin, up to half a second late, so
     * automation ended up in the user's last step and wiped the redo history.)
     *
     * Gestures that overlap, or are bracketed by a ScopedStep, form one step.
     * Quick repeats on one continuous parameter - wheel notches, a held arrow
     * key - are merged into one step as well.
     *
     * Message thread only, except clear(). Deliberately lock-free: gestures
     * arrive while JUCE holds the parameter's own listener lock, so waiting for
     * anything here could deadlock against a host loading state elsewhere.
     * undo() and redo() also restore the preset name, so callers hold the
     * processor's stateLock around them, as around any access to apvts.state.
     * See ADR-020.
     */
    class EditHistory : private juce::AudioProcessorParameter::Listener
    {
    public:
        explicit EditHistory (juce::AudioProcessorValueTreeState& s) : state (s)
        {
            for (auto* parameter : state.processor.getParameters())
                parameter->addListener (this);
        }

        ~EditHistory() override
        {
            for (auto* parameter : state.processor.getParameters())
                parameter->removeListener (this);
        }

        struct ScopedStep
        {
            /** A null history is allowed, and does nothing. */
            explicit ScopedStep (EditHistory* h) : history (h) { if (history != nullptr) history->open(); }
            ~ScopedStep() { if (history != nullptr) history->close(); }
            EditHistory* history;
            JUCE_DECLARE_NON_COPYABLE (ScopedStep)
        };

        bool canUndo() const { return ! clearRequested && position > 0; }
        bool canRedo() const { return ! clearRequested && position < steps.size(); }

        void undo()
        {
            applyPendingClear();
            if (position > 0 && depth == 0)
                restore (steps[--position], false);
        }

        void redo()
        {
            applyPendingClear();
            if (position < steps.size() && depth == 0)
                restore (steps[position++], true);
        }

        /** Any thread. */
        void clear() noexcept { clearRequested = true; }

        /** Changes the stored preset name, as part of the ScopedStep in progress if there is one. */
        static void setPresetName (juce::AudioProcessorValueTreeState& apvts, const juce::String& name, EditHistory* history)
        {
            auto node = apvts.state.getOrCreateChildWithName (params::uiStateNodeID, nullptr);
            if (history != nullptr && history->depth > 0)
            {
                history->pending.presetBefore = node.getProperty (params::presetNamePropertyID).toString();
                history->pending.presetAfter = name;
            }
            node.setProperty (params::presetNamePropertyID, name, nullptr);
        }

    private:
        struct Change
        {
            juce::AudioProcessorParameter* parameter;
            float before, after;
        };

        struct Step
        {
            std::vector<Change> changes;
            juce::String presetBefore, presetAfter; ///< equal unless the step picked a preset
            juce::uint32 time = 0;
        };

        void parameterValueChanged (int, float) override {}

        void parameterGestureChanged (int index, bool starting) override
        {
            if (restoring)
                return;

            if (! starting)
            {
                close();
                return;
            }

            open();
            auto* parameter = state.processor.getParameters()[index];
            for (const auto& change : pending.changes)
                if (change.parameter == parameter)
                    return;
            pending.changes.push_back ({ parameter, parameter->getValue(), 0.0f });
        }

        void applyPendingClear()
        {
            if (! clearRequested.exchange (false))
                return;
            steps.clear();
            pending = {};
            position = 0;
        }

        void open()
        {
            applyPendingClear();
            if (depth++ == 0)
                pending = {};
        }

        void close()
        {
            if (depth == 0)
                return;
            --depth;
            if (depth > 0)
                return;

            applyPendingClear();
            auto step = std::move (pending);
            pending = {};
            for (auto& change : step.changes)
                change.after = change.parameter->getValue();
            std::erase_if (step.changes, [] (const Change& c) { return juce::exactlyEqual (c.before, c.after); });
            if (step.changes.empty())
                return;

            step.time = juce::Time::getMillisecondCounter();
            steps.resize (position); // a new edit ends the redo history

            if (! mergeIntoLast (step))
            {
                if (steps.size() >= maxSteps)
                    steps.erase (steps.begin());
                steps.push_back (std::move (step));
            }
            position = steps.size();
        }

        bool mergeIntoLast (const Step& step)
        {
            if (steps.empty() || step.changes.size() != 1 || steps.back().changes.size() != 1)
                return false;

            auto& last = steps.back();
            if (last.presetBefore != last.presetAfter || step.presetBefore != step.presetAfter)
                return false;

            auto& change = last.changes.front();
            if (change.parameter != step.changes.front().parameter || change.parameter->isDiscrete()
                || step.time - last.time > mergeWindowMs)
                return false;

            change.after = step.changes.front().after;
            last.time = step.time;
            return true;
        }

        void restore (Step& step, bool forwards)
        {
            const juce::ScopedValueSetter<bool> guard (restoring, true);
            for (const auto& change : step.changes)
            {
                change.parameter->beginChangeGesture();
                change.parameter->setValueNotifyingHost (forwards ? change.after : change.before);
                change.parameter->endChangeGesture();
            }
            if (step.presetBefore != step.presetAfter)
                setPresetName (state, forwards ? step.presetAfter : step.presetBefore, nullptr);
            step.time -= mergeWindowMs + 1; // whatever comes next is a new edit
        }

        static constexpr std::size_t maxSteps = 200;
        static constexpr juce::uint32 mergeWindowMs = 600;

        juce::AudioProcessorValueTreeState& state;
        std::vector<Step> steps;
        std::size_t position = 0; ///< steps[0 .. position) can be undone, the rest redone
        Step pending;
        int  depth = 0;           ///< gestures and ScopedSteps currently open
        bool restoring = false;
        std::atomic<bool> clearRequested { false };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditHistory)
    };
}
