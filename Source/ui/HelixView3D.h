#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <vector>

#include "../dsp/HelixEngine.h"
#include "HelixHistory.h"
#include "../EditHistory.h"
#include "Projection3D.h"
#include "SphereSprite.h"

namespace dnaorbit::ui
{
    /**
     * The 3D double-helix visualiser.
     *
     * Real 3D geometry, perspective projection, depth sorting and lighting, all
     * rasterised through JUCE's normal 2D API - which on Windows is Direct2D and
     * on macOS is CoreGraphics, so this is GPU-composited without ever creating an
     * OpenGL context (and therefore without the context-loss and DAW-conflict
     * failure modes that come with one).
     *
     * The helix is the true time-history of the two strands' (x, z) positions, so
     * the DNA shape is a consequence of the physics rather than a decoration, and
     * the running midpoint of the two strands is exactly the centre axis.
     *
     * It is also a control: dragging sets Radius (horizontally) and Depth
     * (vertically), the wheel sets Rate, and a double click resets the first two.
     */
    class HelixView3D : public juce::Component,
                        public juce::SettableTooltipClient,
                        private juce::Timer
    {
    public:
        explicit HelixView3D (dnaorbit::dsp::HelixEngine& engineToWatch);
        ~HelixView3D() override;

        /** Makes the view draggable. The parameters must outlive it. */
        void setControlledParameters (juce::RangedAudioParameter* radius, juce::RangedAudioParameter* depth,
                                      juce::RangedAudioParameter* rate, EditHistory* editHistory);

        /** While bypassed the orbit keeps turning, but you are not hearing it. */
        void setBypassed (bool shouldLookBypassed);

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

        // --- Readouts, polled by the editor at a low rate ------------------------
        bool  isAxisLocked() const noexcept { return axisLocked; }
        float getPanA() const noexcept { return panA; }
        float getPanB() const noexcept { return panB; }
        float getCentroidX() const noexcept { return centroidX; }
        float getPhaseErrorDegrees() const noexcept { return phaseErrorDegrees; }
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

        /**
         * Single source of truth for what a quality tier means, so the tier
         * NUMBER and what it gates can never drift apart.
         */
        void applyQualityTier (int tier);

        void buildFrameGeometry();
        void drawInset (juce::Graphics&) const;
        void drawDragFeedback (juce::Graphics&) const;

        dnaorbit::dsp::HelixEngine& engine;
        HelixHistory history;

        // --- Frame source --------------------------------------------------------
        // Synced to the display when there is one; a plain timer otherwise
        // (offline rendering, screenshots).
        std::unique_ptr<juce::VBlankAttachment> vblank;
        double lastFrameMs = 0.0;

        // --- Cached, size-dependent resources ------------------------------------
        juce::Image background;
        SpriteLadder ladderA, ladderB;
        juce::Image glowA, glowB, glowCentre, glowDrift;
        Projection3D::Fit fit;
        /** Physical pixels per logical pixel the images above were built for. */
        float renderScale = 1.0f;

        // --- Per-frame geometry, reused so paint() never allocates ----------------
        static constexpr int numBuckets = 24;
        using Buckets = std::array<juce::Path, (size_t) numBuckets>;
        Buckets strandPathsA, strandPathsB, highlightPathsA, highlightPathsB, rungPathsA, rungPathsB;
        juce::Path centreLinePath;

        struct NodeDraw { juce::Point<float> position; double depth01; double scale; bool strandB; };
        std::vector<NodeDraw> nodes;

        struct RibbonPoint
        {
            juce::Point<float> screen, normal;
            double depth01 = 0.0;
            float halfWidth = 0.0f;
        };
        std::vector<RibbonPoint> pointsA, pointsB;
        void addRibbon (std::vector<RibbonPoint>&, Buckets& body, Buckets& highlight) const;

        int  pointStride = 1;      ///< draw every n-th stored sample
        int  nodeStride = 7;       ///< in stored samples; a multiple of pointStride
        bool drawHighlights = true, drawGlow = true;
        int  targetFps = 60;

        // Adaptive quality: measured, not guessed.
        double paintTimeEmaMs = 0.0;
        int framesOverBudget = 0;
        int framesUnderBudget = 0;
        int qualityTier = 0;

        // Smoothed on the UI side so the audio thread stays cheap.
        float smoothedRms = 0.0f;
        bool  bypassed = false;

        // Readout state.
        bool  axisLocked = true;
        double lockHoldUntilMs = 0.0;
        float panA = 0.0f, panB = 0.0f, centroidX = 0.0f;
        float phaseErrorDegrees = 0.0f, correlation = 1.0f;

        /** Centroid positions in orbit units, so a resize cannot displace them. */
        std::array<juce::Point<float>, 48> insetCentroidTrail {};
        int insetTrailWrite = 0, insetTrailCount = 0;

        // --- Direct manipulation ---------------------------------------------------
        juce::RangedAudioParameter* radiusParameter = nullptr;
        juce::RangedAudioParameter* depthParameter = nullptr;
        juce::RangedAudioParameter* rateParameter = nullptr;
        EditHistory* edits = nullptr;
        bool rateIsInert = false, hovering = false, dragging = false;
        juce::Point<float> lastDragPosition;
        float dragRadius = 0.0f, dragDepth = 0.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelixView3D)
    };
}
