#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DnaLookAndFeel.h"

namespace dnaorbit::ui
{
    /** The live read-outs beside the helix: shape, motion, opening, correlation, output level. */
    class ReadoutPanel : public juce::Component,
                         public juce::SettableTooltipClient
    {
    public:
        struct Data
        {
            bool  isRealShape = true;       ///< nothing measured on real DNA has been changed
            float secondsPerTurn = 0.0f;
            float pitchMetres = 0.0f;       ///< height of one turn
            float opening = 0.0f;           ///< how far apart the strands are, left to right: see HelixView3D::getOpening()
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
