#include "HelixView3D.h"
#include "DnaLookAndFeel.h"
#include "ParamSlider.h"

#include <algorithm>
#include <cmath>

namespace dnaorbit::ui
{
    namespace
    {
        // In strand radii.
        constexpr double tubeRadius = 0.065;
        constexpr double beadRadius = 0.115;

        double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

        juce::Colour strandColour (int strand)
        {
            return strand == 0 ? DnaLookAndFeel::strandAColour() : DnaLookAndFeel::strandBColour();
        }

        double realPitch() { return dna::Shape().pitch(); }

        /** Which way the sound runs along a strand: +1 towards the right of the picture. */
        double runDirection (const HelixView3D::Geometry& g, int strand) noexcept
        {
            return (strand == 0) == g.readingDirection ? 1.0 : -1.0;
        }

        /** The cross-section occupies a square in the bottom-right corner. */
        juce::Rectangle<float> crossSectionBounds (juce::Rectangle<float> total)
        {
            const float side = juce::jlimit (70.0f, 130.0f, juce::jmin (total.getWidth(), total.getHeight()) * 0.30f);
            return { total.getRight() - side - 8.0f, total.getBottom() - side - 8.0f, side, side };
        }
    }

    HelixView3D::HelixView3D (dnaorbit::dsp::HelixEngine& engineToWatch, std::function<Geometry()> source)
        : engine (engineToWatch), geometrySource (std::move (source))
    {
        setOpaque (true);
        beads.reserve (256);
        for (std::size_t strand = 0; strand < 2; ++strand)
        {
            ribbons[strand].reserve (600);
            for (auto* buckets : { &strandPaths[strand], &highlightPaths[strand], &rungPaths[strand] })
                for (auto& path : *buckets)
                    path.preallocateSpace (400);
        }
    }

    HelixView3D::~HelixView3D()
    {
        stopTimer();
        endDrag();
    }

    void HelixView3D::setControlledParameters (juce::RangedAudioParameter* size, juce::RangedAudioParameter* trail,
                                               juce::RangedAudioParameter* rate, EditHistory* editHistory)
    {
        sizeParameter = size;
        trailParameter = trail;
        rateParameter = rate;
        edits = editHistory;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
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

        // Every tier draws every base pair. Frame rates are divisors of the
        // common 60 Hz refresh, since anything else drops frames unevenly.
        switch (qualityTier)
        {
            case 0:  pointsPerTurn = 72; drawHighlights = true;  drawGlow = true;  targetFps = 60; break;
            case 1:  pointsPerTurn = 48; drawHighlights = true;  drawGlow = true;  targetFps = 30; break;
            default: pointsPerTurn = 30; drawHighlights = false; drawGlow = false; targetFps = 20; break;
        }

        if (isTimerRunning())
            startTimerHz (targetFps);
    }

    // --- Cached resources ----------------------------------------------------------

    void HelixView3D::resized()
    {
        if (getLocalBounds().isEmpty())
            return;

        camera = Projection3D::fit (getWidth(), getHeight(), realPitch());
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
        // Built in physical pixels and as large as the largest use.
        const double nearDiameter = 2.0 * beadRadius * camera.project (0.0, 1.0, 0.0).scale * (double) renderScale;
        const double farDiameter  = 2.0 * beadRadius * camera.project (0.0, -1.0, 0.0).scale * (double) renderScale;
        if (nearDiameter < 3.0)
            return;

        // Skip the rebuild if the scale barely moved (live resize sends many events).
        if (ladders[0].isBuilt() && std::abs (nearDiameter - ladders[0].builtNearestDiameter()) < nearDiameter * 0.06)
            return;

        // A glow has no detail to lose, so it is not built any larger for HiDPI.
        const int glowSize = juce::roundToInt (juce::jlimit (20.0, 200.0, 5.0 * nearDiameter / (double) renderScale));
        for (int strand = 0; strand < 2; ++strand)
        {
            ladders[(size_t) strand].build (strandColour (strand), DnaLookAndFeel::backgroundColour(), nearDiameter, farDiameter);
            glows[(size_t) strand] = SphereSprite::renderGlow (strandColour (strand).interpolatedWith (juce::Colours::white, 0.25f), glowSize);
        }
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

            // The axis the listener travels along.
            g.setColour (DnaLookAndFeel::textColour().withAlpha (0.14f));
            g.fillRect (area.withSizeKeepingCentre (area.getWidth(), 1.0f));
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
        geometry = geometrySource();
        turns = state.turns;
        correlation = state.correlation;
        hasState = true;

        const auto a = dna::strandAtHeight (geometry.shape, 0, 0.0, turns), b = dna::strandAtHeight (geometry.shape, 1, 0.0, turns);
        opening = (float) (0.5 * (b.x - a.x));

        // A one-pole here, so the audio thread only publishes raw levels.
        for (std::size_t strand = 0; strand < 2; ++strand)
        {
            const float db = juce::Decibels::gainToDecibels (state.strandLevel[strand], -100.0f);
            const float wanted = juce::jlimit (0.0f, 1.0f, (db + 54.0f) / 42.0f);
            levels[strand] += (wanted - levels[strand]) * (float) (1.0 - std::exp (-dt / 0.09));
        }

        repaint();
    }

    float HelixView3D::soundAt (int strand, double height) const noexcept
    {
        const double pitch = geometry.shape.pitch();
        const double run = runDirection (geometry, strand) * height / pitch + geometry.entryTurns; // in turns
        const double halfPair = 0.5 / geometry.shape.pairsPerTurn;
        if (run < -halfPair)
            return 0.0f;
        const double arriving = juce::jlimit (0.0, 1.0, (run + halfPair) / (2.0 * halfPair));
        return (float) (arriving * juce::jlimit (0.0, 1.0, 1.0 - run / geometry.trailTurns)) * levels[(size_t) strand];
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
        for (std::size_t strand = 0; strand < 2; ++strand)
        {
            ribbons[strand].clear();
            for (auto* buckets : { &strandPaths[strand], &highlightPaths[strand], &rungPaths[strand] })
                for (auto& path : *buckets)
                    path.clear();
        }
        beads.clear();

        const auto& shape = geometry.shape;
        const double pitch = shape.pitch();
        // A little beyond the edges, where the near strand would otherwise end in view.
        const double reach = camera.halfLength (getWidth()) * 1.16 + 0.2;

        // --- Backbones
        const int points = juce::jlimit (16, 590, juce::roundToInt (2.0 * reach / pitch * pointsPerTurn));
        for (int strand = 0; strand < 2; ++strand)
            for (int i = 0; i <= points; ++i)
            {
                const double height = reach * (2.0 * i / points - 1.0);
                const auto at = dna::strandAtHeight (shape, strand, height, turns);
                const auto projected = camera.project (at.x, at.y, at.z);
                RibbonPoint point;
                point.screen = { (float) projected.x, (float) projected.y };
                point.depth01 = Projection3D::depth01 (at.y);
                point.halfWidth = (float) (tubeRadius * projected.scale);
                point.sound = soundAt (strand, height);
                ribbons[(size_t) strand].push_back (point);
            }

        // --- Base pairs: the very ones the engine lets sound
        const double middle = turns * shape.pairsPerTurn, half = reach / pitch * shape.pairsPerTurn;
        const auto lastPair = (juce::int64) std::floor (middle + half);
        for (auto pair = (juce::int64) std::ceil (middle - half); pair <= lastPair; ++pair)
        {
            std::array<Bead, 2> ends;
            for (int strand = 0; strand < 2; ++strand)
            {
                const auto at = dna::phosphate (shape, strand, (double) pair, turns);
                const auto projected = camera.project (at.x, at.y, at.z);
                ends[(size_t) strand] = { { (float) projected.x, (float) projected.y }, Projection3D::depth01 (at.y),
                                          projected.scale, strand, soundAt (strand, at.z) };
                beads.push_back (ends[(size_t) strand]);
            }

            const auto direction = ends[1].position - ends[0].position;
            const float length = direction.getDistanceFromOrigin();
            if (length < 1.0f)
                continue;
            const float thickness = juce::jmax (0.8f, (float) (0.022 * 0.5 * (ends[0].scale + ends[1].scale)));
            const juce::Point<float> normal { direction.y / length * thickness, -direction.x / length * thickness };
            const auto centre = ends[0].position + direction * 0.5f;
            for (const auto& end : ends)
            {
                const int bucket = juce::jlimit (0, numBuckets - 1, juce::roundToInt (
                    (0.75 * end.depth01 + 0.25 * ends[(size_t) (1 - end.strand)].depth01) * (numBuckets - 1)));
                auto& path = rungPaths[(size_t) end.strand][(size_t) bucket];
                path.startNewSubPath (end.position + normal);
                path.lineTo (centre + normal);
                path.lineTo (centre - normal);
                path.lineTo (end.position - normal);
                path.closeSubPath();
            }
        }

        for (std::size_t strand = 0; strand < 2; ++strand)
            addRibbon (ribbons[strand], strandPaths[strand], highlightPaths[strand]);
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

        if (! hasState || getWidth() <= 0)
            return;

        buildFrameGeometry();
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);

        // Fog per bucket: interpolate toward the background rather than fade,
        // so that nothing compounds where ribbon runs overlap.
        const auto bg = DnaLookAndFeel::backgroundColour();
        const auto fill = [&] (Buckets& paths, int bucket, juce::Colour colour)
        {
            auto& path = paths[(size_t) bucket];
            if (path.isEmpty())
                return;
            const float t = (float) bucket / (float) (numBuckets - 1);
            g.setColour (bg.interpolatedWith (colour, 0.22f + 0.60f * std::pow (t, 0.85f)));
            g.fillPath (path);
        };

        // Far to near. The listener sits on the axis, halfway.
        std::sort (beads.begin(), beads.end(), [] (const Bead& x, const Bead& y) { return x.depth01 < y.depth01; });
        std::size_t nextBead = 0;
        for (int bucket = 0; bucket < numBuckets; ++bucket)
        {
            if (bucket == numBuckets / 2)
                drawListener (g);

            for (int strand = 0; strand < 2; ++strand)
            {
                const auto s = (std::size_t) strand;
                const auto colour = strandColour (strand);
                fill (rungPaths[s], bucket, colour.interpolatedWith (juce::Colours::white, 0.45f).withMultipliedBrightness (0.55f));
                fill (strandPaths[s], bucket, colour.withMultipliedBrightness (0.80f));
                fill (highlightPaths[s], bucket, colour.interpolatedWith (juce::Colours::white, 0.35f));
            }

            // A bead's surface is nearer than its centre, so it goes on top of
            // the ribbon passing through it.
            const double limit = bucket == numBuckets - 1 ? 2.0 : (double) bucket / (double) (numBuckets - 1) - 0.13;
            for (; nextBead < beads.size() && beads[nextBead].depth01 <= limit; ++nextBead)
            {
                const auto& bead = beads[nextBead];
                const auto s = (std::size_t) bead.strand;
                if (! ladders[s].isBuilt())
                    continue;

                if (drawGlow && bead.sound > 0.01f && glows[s].isValid())
                {
                    const float size = (float) glows[s].getWidth() * (float) (bead.scale / camera.project (0.0, 1.0, 0.0).scale)
                                     * (0.75f + 0.6f * bead.sound);
                    g.setOpacity (juce::jlimit (0.0f, 1.0f, bead.sound));
                    g.drawImage (glows[s], juce::Rectangle<float> (size, size).withCentre (bead.position));
                }

                const auto& sprite = ladders[s].forDepth (bead.depth01);
                const float diameter = (float) (2.0 * beadRadius * bead.scale);
                const auto place = juce::Rectangle<float> (diameter, diameter).withCentre (bead.position);
                g.setOpacity (1.0f);
                g.drawImage (sprite, place);
                if (bead.sound > 0.01f)
                {
                    g.setColour (juce::Colours::white.withAlpha (0.75f * bead.sound));
                    g.fillEllipse (place.reduced (diameter * 0.24f));
                }
            }
        }
        g.setOpacity (1.0f);

        drawLabels (g);
        drawCrossSection (g);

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

    void HelixView3D::drawListener (juce::Graphics& g) const
    {
        // To scale, but never too small to be found.
        const float radius = juce::jmax (9.0f, (float) (geometry.headRadius / geometry.radius * camera.scale));
        const juce::Point<float> centre { (float) camera.originX, (float) camera.originY };
        const auto head = juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (centre);
        const auto skin = DnaLookAndFeel::textColour();

        g.setColour (DnaLookAndFeel::backgroundColour().withAlpha (0.8f));
        g.fillEllipse (head.expanded (3.0f));
        // Ears: right above, left below.
        g.setColour (skin.withMultipliedBrightness (0.75f));
        for (const float side : { -1.0f, 1.0f })
            g.fillEllipse (juce::Rectangle<float> (radius * 0.75f, radius * 0.4f).withCentre (centre.translated (0.0f, side * radius)));
        // The nose says which way the listener looks: along the DNA or at the viewer.
        if (geometry.tunnel)
        {
            juce::Path nose;
            nose.addTriangle (centre.translated (radius * 0.8f, -radius * 0.35f), centre.translated (radius * 0.8f, radius * 0.35f),
                              centre.translated (radius * 1.5f, 0.0f));
            g.fillPath (nose);
        }
        g.setColour (skin);
        g.fillEllipse (head);
        if (! geometry.tunnel)
        {
            g.setColour (skin.withMultipliedBrightness (0.6f));
            g.fillEllipse (juce::Rectangle<float> (radius * 0.45f, radius * 0.45f).withCentre (centre));
        }
    }

    void HelixView3D::drawLabels (juce::Graphics& g) const
    {
        g.setFont (DnaLookAndFeel::uiFont (11.0f));
        g.setColour (DnaLookAndFeel::textColour().withAlpha (0.6f));
        auto area = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
        const auto axisRow = area.withSizeKeepingCentre (area.getWidth(), 16.0f).translated (0.0f, -10.0f);
        g.drawText (geometry.tunnel ? jp ("後ろ") : jp ("下"), axisRow, juce::Justification::centredLeft);
        g.drawText (geometry.tunnel ? jp ("前") : jp ("上"), axisRow, juce::Justification::centredRight);

        const auto column = area.withSizeKeepingCentre (60.0f, area.getHeight());
        g.drawText (jp ("右耳側"), column, juce::Justification::centredTop);
        g.drawText (jp ("左耳側"), column, juce::Justification::centredBottom);

        const auto caption = jp ("半径 ") + juce::String (geometry.radius, 2) + jp ("m の DNA の中") + (geometry.tunnel ? juce::String() : jp ("(横に倒して表示)"));
        g.drawText (caption, area, juce::Justification::topRight);

        // What travels on which strand.
        auto row = area.removeFromTop (16.0f);
        for (int strand = 0; strand < 2; ++strand)
        {
            g.setColour (strandColour (strand));
            g.fillEllipse (row.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 8.0f));
            row.removeFromLeft (5.0f);
            g.setColour (DnaLookAndFeel::textColour().withAlpha (0.75f));
            g.drawText (strand == 0 ? jp ("左の音の鎖") : jp ("右の音の鎖"), row.removeFromLeft (70.0f), juce::Justification::centredLeft);
        }
    }

    void HelixView3D::drawCrossSection (juce::Graphics& g) const
    {
        const auto area = crossSectionBounds (getLocalBounds().toFloat());
        const float radius = area.getWidth() * 0.5f - 18.0f; // leaves a ring for the labels
        const auto centre = area.getCentre();
        const auto text = DnaLookAndFeel::textColour();

        g.setColour (DnaLookAndFeel::panelColour().withAlpha (0.80f));
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (DnaLookAndFeel::outlineColour());
        g.drawRoundedRectangle (area, 6.0f, 1.0f);
        g.setColour (text.withAlpha (0.22f));
        g.drawEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (centre), 1.0f);

        // Upright, the top is the front; facing along the DNA, it is up.
        const float vertical = geometry.tunnel ? 1.0f : -1.0f;
        const auto place = [&] (const dna::Point& p, float shrink)
        {
            return centre.translated ((float) p.x * radius * shrink, vertical * (float) p.y * radius * shrink);
        };

        // The sound's trail on each strand, spiralling inwards as it fades.
        const double pitch = geometry.shape.pitch();
        for (int strand = 0; strand < 2; ++strand)
        {
            const auto colour = strandColour (strand);
            const double direction = runDirection (geometry, strand);
            const double length = juce::jmin (geometry.trailTurns, 2.0);
            juce::Point<float> previous;
            for (int i = 0; i <= 48; ++i)
            {
                const double run = length * i / 48.0;
                const auto at = dna::strandAtHeight (geometry.shape, strand, direction * (run - geometry.entryTurns) * pitch, turns);
                const auto position = place (at, 1.0f - 0.55f * (float) (run / 2.0));
                if (i > 0)
                {
                    g.setColour (colour.withAlpha (0.85f * (float) juce::jmax (0.0, 1.0 - run / geometry.trailTurns)));
                    g.drawLine ({ previous, position }, 1.8f);
                }
                previous = position;
            }
            g.setColour (colour);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (place (dna::strandAtHeight (geometry.shape, strand, 0.0, turns), 1.0f)));
        }

        g.setColour (text);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (centre));

        g.setColour (text.withAlpha (0.65f));
        g.setFont (DnaLookAndFeel::uiFont (11.0f));
        g.drawText ("L", area.withWidth (16.0f), juce::Justification::centred);
        g.drawText ("R", area.withLeft (area.getRight() - 16.0f), juce::Justification::centred);
        g.drawText (geometry.tunnel ? jp ("上") : jp ("前"), area.withHeight (16.0f), juce::Justification::centred);
        g.drawText (geometry.tunnel ? jp ("下") : jp ("後"), area.withTop (area.getBottom() - 16.0f), juce::Justification::centred);
    }

    void HelixView3D::drawDragFeedback (juce::Graphics& g) const
    {
        if (sizeParameter == nullptr || ! (dragging || hovering))
            return;

        const auto valueText = [] (const juce::RangedAudioParameter& p) { return p.getCurrentValueAsText() + p.getLabel(); };
        const auto text = dragging
            ? jp ("大きさ ") + valueText (*sizeParameter) + jp ("   鎖での残り ") + valueText (*trailParameter)
            : jp ("ドラッグ: 上下で大きさ・左右で鎖での残り") + (rateIsInert ? juce::String() : jp ("   ホイール: 速さ"));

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
        if (sizeParameter == nullptr || trailParameter == nullptr || ! event.mods.isLeftButtonDown())
            return;

        if (! dragging)
        {
            // Only now: a plain click must not touch the host's automation.
            dragging = true;
            dragSize = sizeParameter->getValue();
            dragTrail = trailParameter->getValue();
            sizeParameter->beginChangeGesture();
            trailParameter->beginChangeGesture();
        }

        const auto delta = event.position - lastDragPosition;
        lastDragPosition = event.position;
        const float sensitivity = event.mods.isShiftDown() ? 0.2f : 1.0f;

        // Accumulated unclamped steps would leave a dead zone after hitting an end.
        dragSize  = juce::jlimit (0.0f, 1.0f, dragSize  - sensitivity * delta.y / (float) juce::jmax (1, getHeight()) * 1.6f);
        dragTrail = juce::jlimit (0.0f, 1.0f, dragTrail + sensitivity * delta.x / (float) juce::jmax (1, getWidth()) * 1.6f);

        const auto apply = [] (juce::RangedAudioParameter& parameter, float value)
        {
            if (! juce::approximatelyEqual (parameter.getValue(), value))
                parameter.setValueNotifyingHost (value);
        };
        apply (*sizeParameter, dragSize);
        apply (*trailParameter, dragTrail);
    }

    void HelixView3D::mouseUp (const juce::MouseEvent&) { endDrag(); }

    void HelixView3D::endDrag()
    {
        if (! dragging)
            return;

        dragging = false;
        sizeParameter->endChangeGesture();
        trailParameter->endChangeGesture();
    }

    void HelixView3D::mouseDoubleClick (const juce::MouseEvent&)
    {
        endDrag();
        const EditHistory::ScopedStep step (edits);
        for (auto* parameter : { sizeParameter, trailParameter })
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
        rateParameter->setValueNotifyingHost (steppedValue (*rateParameter, amount));
        rateParameter->endChangeGesture();
    }
}
