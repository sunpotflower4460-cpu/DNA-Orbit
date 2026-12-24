#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DnaLookAndFeel.h"

namespace dnaorbit::ui
{
    /** The live read-outs beside the helix: axis state, orbit time, correlation, output level. */
    class ReadoutPanel : public juce::Component,
                         public juce::SettableTooltipClient
    {
    public:
        struct Data
        {
            bool  axisLocked = true;
            float secondsPerTurn = 0.0f;
            float panA = 0.0f, panB = 0.0f, centre = 0.0f, phaseErrorDegrees = 0.0f;
            float correlation = 1.0f;
            float peakLeft = 0.0f, peakRight = 0.0f; ///< linear, since the last update
        };

        /** Call at a steady rate; the meters' fall and hold are timed by the clock, not by the calls. */
        void update (const Data&);

        void paint (juce::Graphics&) override;
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

        /** The read-outs in words. */
        juce::String describe() const;

    private:
        struct Meter
        {
            float shownDb = -100.0f, heldDb = -100.0f;
            double holdUntilMs = 0.0, clippedUntilMs = 0.0;
            void push (float peak, double nowMs, double elapsedSeconds);
        };

        Data data;
        Meter left, right;
        double lastUpdateMs = 0.0;
    };
}
