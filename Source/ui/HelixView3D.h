#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <functional>
#include <vector>

#include "../dsp/HelixEngine.h"
#include "../EditHistory.h"
#include "Projection3D.h"
#include "SphereSprite.h"

namespace dnaorbit::ui
{
    /**
     * The DNA the sound is travelling through, drawn from the very geometry the
     * engine computes with (dsp/DnaGeometry.h): every phosphate that sounds is a
     * bead here, at its true proportions, and it lights up as strongly as it is
     * still carrying sound.
     *
     * Rasterised through JUCE's 2D API (Direct2D, CoreGraphics), so there is no
     * OpenGL context to lose.
     *
     * It is also a control: dragging sets the size (vertically) and the trail
     * (horizontally), the wheel sets the rate, a double click resets the first two.
     */
    class HelixView3D : public juce::Component,
                        public juce::SettableTooltipClient,
                        private juce::Timer
    {
    public:
        using Geometry = dnaorbit::dsp::HelixPropagation::Geometry;

        HelixView3D (dnaorbit::dsp::HelixEngine& engineToWatch, std::function<Geometry()> geometrySource);
        ~HelixView3D() override;

        /** Makes the view draggable. The parameters must outlive it. */
        void setControlledParameters (juce::RangedAudioParameter* size, juce::RangedAudioParameter* trail,
                                      juce::RangedAudioParameter* rate, EditHistory* editHistory);

        /** While bypassed the DNA keeps moving, but you are not hearing it. */
        void setBypassed (bool shouldLookBypassed) { bypassed = shouldLookBypassed; }

        /** The wheel does nothing while the host decides the rate. */
        void setRateIsInert (bool isInert) noexcept { rateIsInert = isInert; }

        void paint (juce::Graphics&) override;
        void resized() override;
        void visibilityChanged() override;
        void parentHierarchyChanged() override;

        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        /** How far apart the strands are between left and right, where the listener is.
            0 closed, 1 as wide as can be; negative with the left input's strand on the right. */
        float getOpening() const noexcept { return opening; }
        float getCorrelation() const noexcept { return correlation; }

        double getAveragePaintMs() const noexcept { return paintTimeEmaMs; }
        int    getQualityTier() const noexcept    { return qualityTier; }

    private:
        void timerCallback() override;
        void updateFrameSource();
        void nextFrame();
        void rebuildForScale (float newRenderScale);
        void rebuildBackground();
        void rebuildSprites();
        void endDrag();

        /** The one place that says what a quality tier means. */
        void applyQualityTier (int tier);

        /** 0..1: how much of the sound a strand still carries at this height, on a dB scale. */
        float soundAt (int strand, double height) const noexcept;

        void buildFrameGeometry();
        void drawListener (juce::Graphics&) const;
        void drawLabels (juce::Graphics&) const;
        void drawCrossSection (juce::Graphics&) const;
        void drawDragFeedback (juce::Graphics&) const;

        dnaorbit::dsp::HelixEngine& engine;
        std::function<Geometry()> geometrySource;
        Geometry geometry;
        double turns = 0.0;
        bool   hasState = false;

        // --- Frame source --------------------------------------------------------
        // Synced to the display when there is one; a plain timer otherwise
        // (offline rendering, screenshots).
        std::unique_ptr<juce::VBlankAttachment> vblank;
        double lastFrameMs = 0.0;

        // --- Cached, size-dependent resources ------------------------------------
        juce::Image background;
        std::array<SpriteLadder, 2> ladders;
        std::array<juce::Image, 2> glows;
        Projection3D camera;
        /** Physical pixels per logical pixel the images above were built for. */
        float renderScale = 1.0f;

        // --- Per-frame geometry, reused so paint() rarely allocates ----------------
        static constexpr int numBuckets = 24;
        using Buckets = std::array<juce::Path, (size_t) numBuckets>;
        std::array<Buckets, 2> strandPaths, highlightPaths, rungPaths;

        struct Bead { juce::Point<float> position; double depth01, scale; int strand; float sound; };
        std::vector<Bead> beads;

        struct RibbonPoint
        {
            juce::Point<float> screen, normal;
            double depth01 = 0.0;
            float halfWidth = 0.0f, sound = 0.0f;
        };
        std::array<std::vector<RibbonPoint>, 2> ribbons;
        void addRibbon (std::vector<RibbonPoint>&, Buckets& body, Buckets& highlight) const;

        int  pointsPerTurn = 72;
        bool drawHighlights = true, drawGlow = true;
        int  targetFps = 60;

        // Adaptive quality: measured, not guessed.
        double paintTimeEmaMs = 0.0;
        int framesOverBudget = 0, framesUnderBudget = 0, qualityTier = 0;

        /** Smoothed level of what goes onto each strand, 0..1 on a dB scale. */
        std::array<float, 2> levels {};
        bool  bypassed = false;
        float opening = 0.0f, correlation = 1.0f;

        // --- Direct manipulation ---------------------------------------------------
        juce::RangedAudioParameter* sizeParameter = nullptr;
        juce::RangedAudioParameter* trailParameter = nullptr;
        juce::RangedAudioParameter* rateParameter = nullptr;
        EditHistory* edits = nullptr;
        bool rateIsInert = false, hovering = false, dragging = false;
        juce::Point<float> lastDragPosition;
        float dragSize = 0.0f, dragTrail = 0.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelixView3D)
    };
}
