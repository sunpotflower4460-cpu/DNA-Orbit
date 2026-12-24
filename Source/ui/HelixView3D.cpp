#include "HelixView3D.h"
#include "DnaLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace dnaorbit::ui
{
    namespace
    {
        constexpr double tubeRadiusWorld = 0.075;
        constexpr double nodeRadiusWorld = 0.130;
        constexpr double headRadiusWorld = 0.190;
        constexpr double maxPanStretch = 1.65;
        constexpr float  centroidLockedThreshold = 1.0e-3f;
        constexpr float  symmetryLockThreshold = 0.999f;
        constexpr double lockHoldMs = 250.0;

        double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

        /** Inset occupies a square in the bottom-right corner. */
        juce::Rectangle<float> insetBounds (juce::Rectangle<float> total)
        {
            const float side = juce::jlimit (70.0f, 130.0f, juce::jmin (total.getWidth(), total.getHeight()) * 0.30f);
            return { total.getRight() - side - 8.0f, total.getBottom() - side - 8.0f, side, side };
        }
    }

    HelixView3D::HelixView3D (dnaorbit::dsp::HelixEngine& engineToWatch)
        : engine (engineToWatch)
    {
        setOpaque (true);
        nodes.reserve (2 * (size_t) HelixHistory::size);
        pointsA.reserve ((size_t) HelixHistory::size + 1);
        pointsB.reserve ((size_t) HelixHistory::size + 1);

        for (auto* buckets : { &strandPathsA, &strandPathsB, &highlightPathsA, &highlightPathsB, &rungPathsA, &rungPathsB })
            for (auto& path : *buckets)
                path.preallocateSpace (400);
        centreLinePath.preallocateSpace (600);
    }

    HelixView3D::~HelixView3D()
    {
        stopTimer();
        endDrag();
    }

    void HelixView3D::setControlledParameters (juce::RangedAudioParameter* radius, juce::RangedAudioParameter* depth,
                                               juce::RangedAudioParameter* rate, juce::UndoManager* undoManager)
    {
        radiusParameter = radius;
        depthParameter = depth;
        rateParameter = rate;
        undo = undoManager;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void HelixView3D::setBypassed (bool shouldLookBypassed)
    {
        bypassed = shouldLookBypassed;
    }

    // --- Frame source ------------------------------------------------------------

    void HelixView3D::visibilityChanged()       { updateFrameSource(); }
    void HelixView3D::parentHierarchyChanged()  { updateFrameSource(); }

    void HelixView3D::updateFrameSource()
    {
        // A component with no peer at all is not "hidden by the host", it is
        // detached - which is what offline/screenshot rendering looks like - so
        // let that case animate off a timer. Once a host attaches the editor it
        // always has a peer, and then the display's own refresh drives the
        // animation: a free-running timer beats against it, which reads as
        // judder on a motion this slow and even.
        if (getPeer() == nullptr)
        {
            vblank.reset();
            startTimerHz (targetFps);
        }
        else
        {
            stopTimer();
            if (vblank == nullptr)
                vblank = std::make_unique<juce::VBlankAttachment> (this, [this]
                {
                    // Hosts routinely keep editors alive off-screen; animating one
                    // nobody can see is pure waste on the shared message thread.
                    if (isShowing())
                        nextFrame();
                });
        }
    }

    void HelixView3D::timerCallback() { nextFrame(); }

    void HelixView3D::applyQualityTier (int tier)
    {
        qualityTier = juce::jlimit (0, 2, tier);

        // Every tier draws the WHOLE helix; lower ones draw it with fewer
        // points. Frame rates are divisors of the common 60 Hz refresh, since
        // anything else drops frames unevenly.
        switch (qualityTier)
        {
            case 0:  pointStride = 1; nodeStride = 7;  drawHighlights = true;  drawGlow = true;  targetFps = 60; break;
            case 1:  pointStride = 2; nodeStride = 10; drawHighlights = true;  drawGlow = true;  targetFps = 30; break;
            default: pointStride = 4; nodeStride = 20; drawHighlights = false; drawGlow = false; targetFps = 20; break;
        }

        if (isTimerRunning())
            startTimerHz (targetFps);
    }

    // --- Cached resources ----------------------------------------------------------

    void HelixView3D::resized()
    {
        if (getLocalBounds().isEmpty())
            return;

        fit = Projection3D::computeFit (getWidth(), getHeight(), 10.0, headRadiusWorld * 1.15, maxPanStretch);
        rebuildBackground();
        rebuildSprites();
    }

    void HelixView3D::rebuildForScale (float newRenderScale)
    {
        renderScale = newRenderScale;
        rebuildBackground();
        rebuildSprites();
    }

    void HelixView3D::rebuildSprites()
    {
        // Built in physical pixels and as large as the largest use (the live
        // heads), so sprites are only ever drawn at or below their own size.
        const auto bounds = Projection3D::computeBounds();
        const double invWNear = Projection3D::focalLength / (Projection3D::cameraDistance - bounds.maxViewZ);
        const double invWFar  = Projection3D::focalLength / (Projection3D::cameraDistance - bounds.minViewZ);
        const double pixelsPerWorld = fit.scale * (double) renderScale;

        const double nearDiameter = 2.0 * headRadiusWorld * invWNear * pixelsPerWorld;
        const double farDiameter  = 2.0 * headRadiusWorld * invWFar  * pixelsPerWorld;

        if (nearDiameter < 3.0)
            return;

        // Skip the rebuild if the scale barely moved (live resize sends many events).
        if (ladderA.isBuilt() && std::abs (nearDiameter - ladderA.builtNearestDiameter()) < nearDiameter * 0.06)
            return;

        const auto bg = DnaLookAndFeel::backgroundColour();
        ladderA.build (DnaLookAndFeel::strandAColour(), bg, nearDiameter, farDiameter);
        ladderB.build (DnaLookAndFeel::strandBColour(), bg, nearDiameter, farDiameter);

        // A glow has no detail to lose, so it is not built any larger for HiDPI.
        const int glowSize = juce::roundToInt (juce::jlimit (24.0, 200.0, 3.2 * nearDiameter / (double) renderScale));
        glowA = SphereSprite::renderGlow (DnaLookAndFeel::strandAColour(), glowSize);
        glowB = SphereSprite::renderGlow (DnaLookAndFeel::strandBColour(), glowSize);
        glowCentre = SphereSprite::renderGlow (DnaLookAndFeel::centreLockedColour(), glowSize);
        glowDrift = SphereSprite::renderGlow (DnaLookAndFeel::centreDriftColour(), glowSize);
    }

    void HelixView3D::rebuildBackground()
    {
        const int w = juce::roundToInt ((float) getWidth() * renderScale);
        const int h = juce::roundToInt ((float) getHeight() * renderScale);
        if (w <= 0 || h <= 0)
            return;

        juce::Image image { juce::Image::RGB, w, h, true, juce::SoftwareImageType() };
        {
            juce::Graphics g { image };
            g.addTransform (juce::AffineTransform::scale ((float) w / (float) getWidth(),
                                                          (float) h / (float) getHeight()));
            const auto area = getLocalBounds().toFloat();
            const auto bg = DnaLookAndFeel::backgroundColour();

            g.setGradientFill (juce::ColourGradient (bg.interpolatedWith (juce::Colour (0xff1a2850), 0.55f),
                                                      area.getCentreX(), area.getCentreY(),
                                                      bg.darker (0.35f), area.getX(), area.getBottom(), true));
            g.fillRect (area);

            // The dead-straight ideal centre axis. Drawing the live midpoint over
            // this reference is what makes "exactly zero" visible: when locked, the
            // live line sits precisely on top of it.
            const float axisX = (float) fit.toScreenX (0.0);
            g.setColour (DnaLookAndFeel::textColour().withAlpha (0.18f));
            g.drawLine (axisX, (float) fit.toScreenY (Projection3D::project (0.0, 1.0, 0.0).y),
                        axisX, (float) fit.toScreenY (Projection3D::project (0.0, -1.0, 0.0).y), 1.0f);

            const auto inset = insetBounds (area);
            g.setColour (DnaLookAndFeel::panelColour().withAlpha (0.55f));
            g.fillRoundedRectangle (inset, 6.0f);
            g.setColour (DnaLookAndFeel::outlineColour());
            g.drawRoundedRectangle (inset, 6.0f, 1.0f);
        }

        background = juce::NativeImageType().convert (image);
    }

    // --- Per-frame state -------------------------------------------------------------

    void HelixView3D::nextFrame()
    {
        const double now = nowMs();
        const double sinceLast = now - lastFrameMs;

        // On faster displays, skip refreshes down to the target rate (the slack
        // keeps ordinary timing jitter from skipping one too many).
        if (sinceLast < 1000.0 / (double) targetFps - 3.0)
            return;
        lastFrameMs = now;
        const double dt = juce::jlimit (0.001, 0.25, sinceLast * 0.001);

        const auto state = engine.getVisualState();

        // A host feeding NaN audio would otherwise put NaN into a Path, which the
        // rasteriser handles very badly.
        const auto safe = [] (float v, float fallback)
        {
            return std::isfinite (v) ? v : fallback;
        };

        HelixHistory::Live live;
        live.phaseA = std::isfinite (state.phaseA) ? state.phaseA : 0.0;
        live.phi = (double) safe (state.phi, (float) orbitmath::pi);
        live.radius01 = (double) juce::jlimit (0.0f, 1.0f, safe (state.radius01, 0.8f));

        // Float rounding of a locked phi would otherwise show up as a faint
        // tremble in the readouts.
        if (std::abs (live.phi - orbitmath::pi) < 1.0e-6)
            live.phi = orbitmath::pi;

        if (! history.isPrimed())
            history.reset (live);
        else
            history.advance (live);

        // Readouts.
        const auto posA = orbitmath::computePosition (live.phaseA, live.radius01);
        const auto posB = orbitmath::computePosition (live.phaseA + live.phi, live.radius01);
        const auto centroid = orbitmath::computeCentroid (posA, posB);

        panA = (float) posA.x;
        panB = (float) posB.x;
        centroidX = (float) centroid.x;
        correlation = juce::jlimit (-1.0f, 1.0f, safe (state.correlation, 1.0f));

        const double phaseError = orbitmath::shortestAngleDelta (orbitmath::pi, orbitmath::wrapTwoPi (live.phi));
        phaseErrorDegrees = (float) (phaseError * 180.0 / orbitmath::pi);

        // Lock detection needs the symmetry gate, not just the centroid distance:
        // centroidDistance is proportional to |cos(phi/2)|, which passes through zero
        // every time phi sweeps through pi while drifting. Testing the distance alone
        // makes the label flash "LOCKED" mid-drift.
        if (safe (state.symmetry01, 1.0f) >= symmetryLockThreshold
            && safe (state.centroidDistance, 0.0f) < centroidLockedThreshold)
        {
            axisLocked = true;
            lockHoldUntilMs = now + lockHoldMs;
        }
        else if (now > lockHoldUntilMs)
        {
            axisLocked = false;
        }

        // UI-side one-pole on the level, so the audio thread only publishes raw RMS.
        const float rms = juce::jlimit (0.0f, 4.0f, safe (state.outputRms, 0.0f));
        smoothedRms += (rms - smoothedRms) * (float) (1.0 - std::exp (-dt / 0.11));

        // Centroid wander trail for the inset.
        insetCentroidTrail[(size_t) insetTrailWrite] = { (float) centroid.x, (float) centroid.z };
        insetTrailWrite = (insetTrailWrite + 1) % (int) insetCentroidTrail.size();
        insetTrailCount = juce::jmin (insetTrailCount + 1, (int) insetCentroidTrail.size());

        repaint();
    }

    void HelixView3D::addRibbon (std::vector<RibbonPoint>& points, Buckets& body, Buckets& highlight) const
    {
        const int count = (int) points.size();
        if (count < 2)
            return;

        // One normal per POINT, from the direction through its neighbours, so
        // consecutive quads share their joint edge exactly.
        juce::Point<float> previous { 0.0f, 1.0f };
        for (int i = 0; i < count; ++i)
        {
            const auto direction = points[(size_t) juce::jmin (i + 1, count - 1)].screen
                                 - points[(size_t) juce::jmax (i - 1, 0)].screen;
            const float length = direction.getDistanceFromOrigin();
            if (length > 1.0e-3f)
                previous = { direction.y / length, -direction.x / length };
            points[(size_t) i].normal = previous;
        }

        const auto bucketOf = [&] (int i)
        {
            const double depth = 0.5 * (points[(size_t) i].depth01 + points[(size_t) i + 1].depth01);
            return juce::jlimit (0, numBuckets - 1, juce::roundToInt (depth * (numBuckets - 1)));
        };

        // A run of quads at the same depth becomes ONE outline: as separate
        // shapes, anti-aliasing leaves a hairline of background at every joint.
        const auto addStrip = [&] (juce::Path& path, int first, int last, float from, float to)
        {
            const auto edge = [&] (int i, float side)
            {
                const auto& p = points[(size_t) i];
                return p.screen + p.normal * (p.halfWidth * side);
            };

            path.startNewSubPath (edge (first, from));
            for (int i = first + 1; i <= last; ++i)
                path.lineTo (edge (i, from));
            for (int i = last; i >= first; --i)
                path.lineTo (edge (i, to));
            path.closeSubPath();
        };

        for (int first = 0; first + 1 < count;)
        {
            const int bucket = bucketOf (first);
            int last = first + 1;
            while (last + 1 < count && bucketOf (last) == bucket)
                ++last;

            // Overlap the neighbouring runs by one quad, for the same reason.
            const int from = juce::jmax (0, first - 1), to = juce::jmin (count - 1, last + 1);
            addStrip (body[(size_t) bucket], from, to, 1.0f, -1.0f);
            if (drawHighlights)
                addStrip (highlight[(size_t) bucket], from, to, 0.55f, 0.05f);

            first = last;
        }
    }

    void HelixView3D::buildFrameGeometry()
    {
        for (auto* buckets : { &strandPathsA, &strandPathsB, &highlightPathsA, &highlightPathsB, &rungPathsA, &rungPathsB })
            for (auto& path : *buckets)
                path.clear();
        centreLinePath.clear();
        nodes.clear();
        pointsA.clear();
        pointsB.clear();

        const auto addRung = [this] (const RibbonPoint& a, const RibbonPoint& b)
        {
            const auto direction = b.screen - a.screen;
            const float length = direction.getDistanceFromOrigin();
            if (length < 1.0f)
                return;

            // A base pair: each half belongs to, and is shaded with, its strand.
            const float thickness = juce::jmax (1.0f, 0.24f * 0.5f * (a.halfWidth + b.halfWidth));
            const juce::Point<float> normal { direction.y / length * thickness, -direction.x / length * thickness };
            const auto middle = a.screen + direction * 0.5f;
            const double middleDepth = 0.5 * (a.depth01 + b.depth01);

            const auto addHalf = [&] (Buckets& target, const RibbonPoint& end)
            {
                // Starts at the bead's surface rather than at its centre.
                const float beadRadius = end.halfWidth * (float) (nodeRadiusWorld / tubeRadiusWorld);
                const auto start = end.screen + (middle - end.screen) * juce::jmin (0.9f, 1.7f * beadRadius / length);
                const int bucket = juce::jlimit (0, numBuckets - 1,
                                                 juce::roundToInt (0.5 * (end.depth01 + middleDepth) * (numBuckets - 1)));
                auto& path = target[(size_t) bucket];
                path.startNewSubPath (start + normal);
                path.lineTo (middle + normal);
                path.lineTo (middle - normal);
                path.lineTo (start - normal);
                path.closeSubPath();
            };

            addHalf (rungPathsA, a);
            addHalf (rungPathsB, b);
        };

        const auto addPoint = [&] (double phaseA, double phi, double radius01, double age, bool isNode)
        {
            const double worldY = 1.0 - 2.0 * age;
            // The oldest end tapers away instead of being cut off.
            const double taper = juce::jlimit (0.0, 1.0, (1.0 - age) / 0.12);
            const auto pa = orbitmath::computePosition (phaseA, radius01);
            const auto pb = orbitmath::computePosition (phaseA + phi, radius01);

            const auto toPoint = [&] (const Projection3D::Projected& proj)
            {
                RibbonPoint point;
                point.screen = { (float) fit.toScreenX (proj.x), (float) fit.toScreenY (proj.y) };
                point.depth01 = Projection3D::depth01 (proj.viewZ);
                point.halfWidth = (float) (tubeRadiusWorld * proj.invW * fit.scale * taper);
                return point;
            };

            const auto projA = Projection3D::project (pa.x, worldY, pa.z);
            const auto projB = Projection3D::project (pb.x, worldY, pb.z);
            pointsA.push_back (toPoint (projA));
            pointsB.push_back (toPoint (projB));

            // Centre line: the midpoint, computed with the very same OrbitMath
            // functions the audio path uses. With phi == pi this is exactly zero.
            const auto centroid = orbitmath::computeCentroid (pa, pb);
            const auto projMid = Projection3D::project (centroid.x, worldY, centroid.z);
            const juce::Point<float> mid { (float) fit.toScreenX (projMid.x), (float) fit.toScreenY (projMid.y) };

            if (pointsA.size() == 1) // isEmpty() stays true until the first lineTo()
                centreLinePath.startNewSubPath (mid);
            else
                centreLinePath.lineTo (mid);

            if (isNode)
            {
                nodes.push_back ({ pointsA.back().screen, pointsA.back().depth01, projA.invW * taper, false });
                nodes.push_back ({ pointsB.back().screen, pointsB.back().depth01, projB.invW * taper, true });
                addRung (pointsA.back(), pointsB.back());
            }
        };

        // The live position first, so the strands always reach their heads.
        const auto& live = history.liveState();
        addPoint (live.phaseA, live.phi, live.radius01, 0.0, false);

        for (int i = 0; i < HelixHistory::size; ++i)
        {
            // Picked by sequence, not by age, so that what is drawn travels
            // with the helix; the oldest sample is always included.
            const int sequence = history.sequenceOf (i);
            if (sequence % pointStride != 0 && i != HelixHistory::size - 1)
                continue;

            const auto& sample = history.at (i);
            addPoint (sample.phaseA, sample.phi, sample.radius01, history.ageOf (i), sequence % nodeStride == 0);
        }

        addRibbon (pointsA, strandPathsA, highlightPathsA);
        addRibbon (pointsB, strandPathsB, highlightPathsB);
    }

    // --- Painting ----------------------------------------------------------------------

    void HelixView3D::paint (juce::Graphics& g)
    {
        const auto startTicks = juce::Time::getHighResolutionTicks();

        const float physicalScale = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (std::abs (physicalScale - renderScale) > 0.01f)
            rebuildForScale (physicalScale);

        if (background.isValid())
            g.drawImage (background, getLocalBounds().toFloat());
        else
            g.fillAll (DnaLookAndFeel::backgroundColour());

        if (! history.isPrimed() || getWidth() <= 0)
            return;

        buildFrameGeometry();

        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);

        const auto bg = DnaLookAndFeel::backgroundColour();
        const auto colourA = DnaLookAndFeel::strandAColour();
        const auto colourB = DnaLookAndFeel::strandBColour();

        // Fog per bucket: interpolate toward the background. Fog only, not alpha -
        // over a near-black background they look the same, and keeping the fills
        // opaque avoids compounding alpha where ribbon runs overlap.
        const auto fogged = [&bg] (juce::Colour c, int bucket)
        {
            const float t = (float) bucket / (float) (numBuckets - 1);
            return bg.interpolatedWith (c, 0.28f + 0.72f * std::pow (t, 0.85f));
        };

        const auto fill = [&] (Buckets& paths, int bucket, juce::Colour colour)
        {
            auto& path = paths[(size_t) bucket];
            if (! path.isEmpty())
            {
                g.setColour (fogged (colour, bucket));
                g.fillPath (path);
            }
        };

        const auto drawSphere = [&] (const SpriteLadder& ladder, juce::Point<float> centre, double depth01, double diameter)
        {
            if (! ladder.isBuilt())
                return;
            const auto& sprite = ladder.forDepth (depth01);
            const float spriteSize = (float) sprite.getWidth();
            if (spriteSize <= 0.0f)
                return;
            const float s = (float) diameter / spriteSize;
            g.setOpacity (1.0f);
            g.drawImageTransformed (sprite, juce::AffineTransform::scale (s)
                                                .translated (centre.x - (float) diameter * 0.5f,
                                                             centre.y - (float) diameter * 0.5f));
        };

        // Fills go far-to-near via the bucket loop; spheres are sorted so they
        // emit in depth order as each bucket is reached.
        std::size_t nodeIndex = 0;
        std::sort (nodes.begin(), nodes.end(),
                   [] (const NodeDraw& x, const NodeDraw& y) { return x.depth01 < y.depth01; });

        const auto rungA = colourA.interpolatedWith (juce::Colours::white, 0.45f).withMultipliedBrightness (0.62f);
        const auto rungB = colourB.interpolatedWith (juce::Colours::white, 0.45f).withMultipliedBrightness (0.62f);
        const auto highlightA = colourA.interpolatedWith (juce::Colours::white, 0.38f);
        const auto highlightB = colourB.interpolatedWith (juce::Colours::white, 0.38f);

        for (int bucket = 0; bucket < numBuckets; ++bucket)
        {
            const double bucketDepth = (double) bucket / (double) (numBuckets - 1);

            fill (rungPathsA, bucket, rungA);
            fill (rungPathsB, bucket, rungB);
            fill (strandPathsA, bucket, colourA.withMultipliedBrightness (0.88f));
            fill (highlightPathsA, bucket, highlightA);
            fill (strandPathsB, bucket, colourB.withMultipliedBrightness (0.88f));
            fill (highlightPathsB, bucket, highlightB);

            // A bead's surface is nearer than its centre, so it goes on top of
            // the ribbon passing through it.
            constexpr double beadDepth = 0.11;
            while (nodeIndex < nodes.size()
                   && (nodes[nodeIndex].depth01 + beadDepth <= bucketDepth || bucket == numBuckets - 1))
            {
                const auto& node = nodes[nodeIndex++];
                drawSphere (node.strandB ? ladderB : ladderA, node.position, node.depth01,
                            2.0 * nodeRadiusWorld * node.scale * fit.scale);
            }
        }

        // --- Centre line: the physics made visible --------------------------------
        const auto centreColour = axisLocked ? DnaLookAndFeel::centreLockedColour()
                                             : DnaLookAndFeel::centreDriftColour();

        g.setColour (centreColour.withAlpha (0.20f));
        g.strokePath (centreLinePath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                            juce::PathStrokeType::rounded));
        g.setColour (centreColour.withAlpha (axisLocked ? 0.95f : 0.85f));
        g.strokePath (centreLinePath, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved,
                                                            juce::PathStrokeType::rounded));

        // --- Live heads, with an audio-reactive glow -------------------------------
        const auto& live = history.liveState();
        const auto pa = orbitmath::computePosition (live.phaseA, live.radius01);
        const auto pb = orbitmath::computePosition (live.phaseA + live.phi, live.radius01);
        const auto projA = Projection3D::project (pa.x, 1.0, pa.z);
        const auto projB = Projection3D::project (pb.x, 1.0, pb.z);
        const float glowOpacity = juce::jlimit (0.12f, 0.85f, 0.18f + 2.0f * smoothedRms);

        const auto drawGlowAt = [&] (const juce::Image& glow, juce::Point<float> centre, float opacity, float scale)
        {
            if (! drawGlow || ! glow.isValid())
                return;
            const float size = (float) glow.getWidth() * scale;
            g.setOpacity (opacity);
            g.drawImageTransformed (glow, juce::AffineTransform::scale (scale)
                                              .translated (centre.x - size * 0.5f, centre.y - size * 0.5f));
            g.setOpacity (1.0f);
        };

        const auto drawHead = [&] (const juce::Image& glow, const SpriteLadder& ladder, const Projection3D::Projected& proj)
        {
            const juce::Point<float> centre { (float) fit.toScreenX (proj.x), (float) fit.toScreenY (proj.y) };
            drawGlowAt (glow, centre, glowOpacity, 1.0f);
            drawSphere (ladder, centre, Projection3D::depth01 (proj.viewZ),
                        2.0 * headRadiusWorld * proj.invW * fit.scale);
        };

        // The nearer head goes on top.
        if (projA.viewZ <= projB.viewZ)
        {
            drawHead (glowA, ladderA, projA);
            drawHead (glowB, ladderB, projB);
        }
        else
        {
            drawHead (glowB, ladderB, projB);
            drawHead (glowA, ladderA, projA);
        }

        const auto axisTop = Projection3D::project (0.0, 1.0, 0.0);
        drawGlowAt (axisLocked ? glowCentre : glowDrift,
                    { (float) fit.toScreenX (axisTop.x), (float) fit.toScreenY (axisTop.y) }, glowOpacity * 0.4f, 0.6f);

        drawInset (g);

        if (bypassed)
        {
            g.setColour (bg.withAlpha (0.62f));
            g.fillAll();
            g.setColour (DnaLookAndFeel::textColour());
            g.setFont (DnaLookAndFeel::uiFont (18.0f, true));
            g.drawText (jp ("バイパス中 — 原音をそのまま出力しています"), getLocalBounds(), juce::Justification::centred);
        }

        drawDragFeedback (g);

        // --- Adaptive quality, driven by measurement rather than guesswork ---------
        const double elapsedMs = (double) (juce::Time::getHighResolutionTicks() - startTicks)
                               * 1000.0 / (double) juce::Time::getHighResolutionTicksPerSecond();
        paintTimeEmaMs += (elapsedMs - paintTimeEmaMs) * 0.1;

        // The message thread is shared with the host and every other plugin, so
        // the budget is a fraction of the frame at full rate.
        constexpr double budgetMs[] = { 7.0, 12.0 };
        if (qualityTier < 2 && paintTimeEmaMs > budgetMs[qualityTier])
        {
            framesUnderBudget = 0;
            if (++framesOverBudget > 20)
            {
                framesOverBudget = 0;
                applyQualityTier (qualityTier + 1);
            }
        }
        else
        {
            framesOverBudget = 0;
            if (qualityTier > 0 && paintTimeEmaMs < budgetMs[qualityTier - 1] * 0.4)
            {
                if (++framesUnderBudget > 120)
                {
                    framesUnderBudget = 0;
                    applyQualityTier (qualityTier - 1);
                }
            }
            else
            {
                framesUnderBudget = 0;
            }
        }
    }

    void HelixView3D::drawDragFeedback (juce::Graphics& g) const
    {
        if (radiusParameter == nullptr || ! (dragging || hovering))
            return;

        const auto valueText = [] (const juce::RangedAudioParameter& p) { return p.getCurrentValueAsText() + p.getLabel(); };
        const auto text = dragging
            ? jp ("広がり ") + valueText (*radiusParameter) + jp ("   立体感 ") + valueText (*depthParameter)
            : jp ("ドラッグ: 左右で広がり・上下で立体感") + (rateIsInert ? juce::String() : jp ("   ホイール: 速さ"));

        const auto font = DnaLookAndFeel::uiFont (12.0f, dragging);
        const float width = juce::GlyphArrangement::getStringWidth (font, text) + 20.0f;
        const auto box = juce::Rectangle<float> (10.0f, (float) getHeight() - 32.0f, width, 22.0f);

        g.setColour (DnaLookAndFeel::panelColour().withAlpha (0.85f));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (DnaLookAndFeel::textColour().withAlpha (dragging ? 1.0f : 0.8f));
        g.setFont (font);
        g.drawText (text, box, juce::Justification::centred);
    }

    // --- Direct manipulation ----------------------------------------------------------------

    void HelixView3D::mouseEnter (const juce::MouseEvent&) { hovering = true; }
    void HelixView3D::mouseExit (const juce::MouseEvent&)  { hovering = false; }

    void HelixView3D::mouseDown (const juce::MouseEvent& event)
    {
        lastDragPosition = event.position;
    }

    void HelixView3D::mouseDrag (const juce::MouseEvent& event)
    {
        if (radiusParameter == nullptr || depthParameter == nullptr || ! event.mods.isLeftButtonDown())
            return;

        if (! dragging)
        {
            // Only now: a plain click must not touch the host's automation.
            if (undo != nullptr)
                undo->beginNewTransaction();

            dragging = true;
            dragRadius = radiusParameter->getValue();
            dragDepth = depthParameter->getValue();
            radiusParameter->beginChangeGesture();
            depthParameter->beginChangeGesture();
        }

        const auto delta = event.position - lastDragPosition;
        lastDragPosition = event.position;
        const float sensitivity = event.mods.isShiftDown() ? 0.2f : 1.0f;

        // Accumulated unclamped steps would leave a dead zone after hitting an end.
        dragRadius = juce::jlimit (0.0f, 1.0f, dragRadius + sensitivity * delta.x / (float) juce::jmax (1, getWidth()) * 1.6f);
        dragDepth  = juce::jlimit (0.0f, 1.0f, dragDepth  - sensitivity * delta.y / (float) juce::jmax (1, getHeight()) * 1.6f);

        const auto apply = [] (juce::RangedAudioParameter& parameter, float value)
        {
            if (! juce::approximatelyEqual (parameter.getValue(), value))
                parameter.setValueNotifyingHost (value);
        };
        apply (*radiusParameter, dragRadius);
        apply (*depthParameter, dragDepth);
    }

    void HelixView3D::mouseUp (const juce::MouseEvent&) { endDrag(); }

    void HelixView3D::endDrag()
    {
        if (! dragging)
            return;

        dragging = false;
        radiusParameter->endChangeGesture();
        depthParameter->endChangeGesture();
    }

    void HelixView3D::mouseDoubleClick (const juce::MouseEvent&)
    {
        endDrag();
        for (auto* parameter : { radiusParameter, depthParameter })
        {
            if (parameter == nullptr)
                continue;
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->getDefaultValue());
            parameter->endChangeGesture();
        }
    }

    void HelixView3D::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
    {
        if (rateParameter == nullptr || rateIsInert)
            return;

        const float direction = wheel.isReversed ? -1.0f : 1.0f;
        const float amount = direction * wheel.deltaY * (event.mods.isShiftDown() ? 0.04f : 0.2f);
        if (juce::approximatelyEqual (amount, 0.0f))
            return;

        rateParameter->beginChangeGesture();
        rateParameter->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, rateParameter->getValue() + amount));
        rateParameter->endChangeGesture();
    }

    void HelixView3D::drawInset (juce::Graphics& g) const
    {
        const auto area = insetBounds (getLocalBounds().toFloat());
        const auto& live = history.liveState();
        const float radiusPx = area.getWidth() * 0.5f - 17.0f; // leaves a ring for the labels
        const auto centre = area.getCentre();

        // The true orbit is an ellipse: OrbitMath scales only x by radius, so at
        // Radius 0% it collapses to a vertical line. Draw that honestly - it is
        // exactly what the inset exists to explain.
        const float semiX = juce::jmax (0.5f, (float) live.radius01 * radiusPx);
        g.setColour (DnaLookAndFeel::textColour().withAlpha (0.35f));
        g.drawEllipse (centre.x - semiX, centre.y - radiusPx, semiX * 2.0f, radiusPx * 2.0f, 1.0f);

        const auto toInset = [&] (double x, double z)
        {
            return juce::Point<float> (centre.x + (float) x * radiusPx,
                                        centre.y - (float) z * radiusPx);
        };

        const auto pa = orbitmath::computePosition (live.phaseA, live.radius01);
        const auto pb = orbitmath::computePosition (live.phaseA + live.phi, live.radius01);
        const auto centroid = orbitmath::computeCentroid (pa, pb);

        const auto screenA = toInset (pa.x, pa.z);
        const auto screenB = toInset (pb.x, pb.z);

        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.drawLine ({ screenA, screenB }, 1.0f);

        // Centroid wander trail: drift renders as a visible scribble instead of a
        // stationary dot. Oldest first, so it fades towards its tail.
        if (! axisLocked)
        {
            const int capacity = (int) insetCentroidTrail.size();
            for (int i = 0; i < insetTrailCount; ++i)
            {
                const auto& p = insetCentroidTrail[(size_t) ((insetTrailWrite - insetTrailCount + i + capacity) % capacity)];
                g.setColour (DnaLookAndFeel::centreDriftColour().withAlpha (0.08f + 0.40f * (float) i / (float) capacity));
                g.fillEllipse (juce::Rectangle<float> (2.4f, 2.4f).withCentre (toInset ((double) p.x, (double) p.y)));
            }
        }

        g.setColour (DnaLookAndFeel::strandAColour());
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (screenA));
        g.setColour (DnaLookAndFeel::strandBColour());
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (screenB));

        g.setColour (axisLocked ? DnaLookAndFeel::centreLockedColour() : DnaLookAndFeel::centreDriftColour());
        g.fillEllipse (juce::Rectangle<float> (4.5f, 4.5f).withCentre (toInset (centroid.x, centroid.z)));

        g.setColour (DnaLookAndFeel::textColour().withAlpha (0.65f));
        g.setFont (DnaLookAndFeel::uiFont (11.0f));
        g.drawText ("L", area.withWidth (16.0f), juce::Justification::centred);
        g.drawText ("R", area.withLeft (area.getRight() - 16.0f), juce::Justification::centred);
        g.drawText (jp ("前"), area.withHeight (16.0f), juce::Justification::centred);
        g.drawText (jp ("後"), area.withTop (area.getBottom() - 16.0f), juce::Justification::centred);
    }
}
