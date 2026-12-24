#include "HelixEngine.h"

namespace dnaorbit::dsp
{
    void HelixEngine::prepare (double newSampleRate, int maximumBlockSize, int /*maxChannelsHint*/)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;

        const double smoothParamSeconds = 0.05;   // 50 ms for standard parameters
        const double nullCoreSeconds    = 0.12;   // 120 ms mode-switch crossfade
        const double softBypassSeconds  = 0.03;   // 30 ms Soft Bypass / Mono Preview crossfade (ADR-008/009)

        radiusSmoothed.reset (sampleRate, smoothParamSeconds);
        depthSmoothed.reset (sampleRate, smoothParamSeconds);
        symmetrySmoothed.reset (sampleRate, smoothParamSeconds);
        coreSmoothed.reset (sampleRate, smoothParamSeconds);
        mixSmoothed.reset (sampleRate, smoothParamSeconds);
        outputGainSmoothed.reset (sampleRate, smoothParamSeconds);
        nullCoreMixSmoothed.reset (sampleRate, nullCoreSeconds);
        rateHzSmoothed.reset (sampleRate, smoothParamSeconds);
        autoGainAmountSmoothed.reset (sampleRate, nullCoreSeconds);
        stereoPreserveSmoothed.reset (sampleRate, smoothParamSeconds);
        softBypassSmoothed.reset (sampleRate, softBypassSeconds);
        monoPreviewSmoothed.reset (sampleRate, softBypassSeconds);

        const double characterSeconds = 0.12;
        backAttenSmoothed.reset (sampleRate, characterSeconds);
        backCutoffSmoothed.reset (sampleRate, characterSeconds);
        bassAnchorHzSmoothed.reset (sampleRate, smoothParamSeconds);
        bassAmountSmoothed.reset (sampleRate, smoothParamSeconds);

        lowPassA.prepare (sampleRate);
        lowPassB.prepare (sampleRate);

        bassAnchorL.prepare (sampleRate);
        bassAnchorR.prepare (sampleRate);

        // Enough headroom for max back-delay (14ms at Character=Deep) + max
        // twist (20ms) + margin. 60ms budgeted comfortably covers the 34ms
        // actually needed.
        const auto maxDelaySamples = (int) std::ceil (0.06 * sampleRate) + 16;
        delayA.prepare (maxDelaySamples);
        delayB.prepare (maxDelaySamples);
        juce::ignoreUnused (maximumBlockSize); // nothing here is sized by the block

        resyncSamplesTotal = juce::jmax (1, (int) std::round (resyncDurationSeconds * sampleRate));

        // Standard EMA envelope-follower coefficient: state moves toward the
        // interval's mean by a fraction (1 - coefficient) each interval, so
        // it reaches ~63% of a step change after correlationTimeConstantSeconds.
        corrCoefficient = (float) std::exp (-(double) controlInterval / (correlationTimeConstantSeconds * sampleRate));
        hostLockDecay = std::exp (-(double) controlInterval / (hostLockTimeConstantSeconds * sampleRate));
        hostDriftDecay = std::exp (-(double) controlInterval / (hostDriftTimeConstantSeconds * sampleRate));
        ghostTotal = juce::jmax (1, (int) std::round (jumpCrossfadeSeconds * sampleRate));

        isPrepared = true;
        reset();
    }

    void HelixEngine::reset()
    {
        thetaA = 0.0;
        thetaB = orbitmath::pi;
        phaseAccumA = 0.0;
        symmetryLocked = true;
        resyncStartError = 0.0;
        resyncSamplesRemaining = 0;
        wasHostPlaying = false;
        hostLockActive = false;
        hostTheta = 0.0;
        hostTurns = 0.0;
        hostIncrement = 0.0;
        intervalStepA = 0.0;
        intervalStepPhi = 0.0;
        samplesLeftInInterval = 0;
        ghostRemaining = olderGhostRemaining = 0;
        controlsPrimed = false;

        lowPassA.reset();
        lowPassB.reset();
        delayA.reset();
        delayB.reset();
        bassAnchorL.reset();
        bassAnchorR.reset();

        radiusSmoothed.setCurrentAndTargetValue (radiusSmoothed.getCurrentValue());
        depthSmoothed.setCurrentAndTargetValue (depthSmoothed.getCurrentValue());
        symmetrySmoothed.setCurrentAndTargetValue (symmetrySmoothed.getCurrentValue());
        delays = delaysWanted;
        coreSmoothed.setCurrentAndTargetValue (coreSmoothed.getCurrentValue());
        mixSmoothed.setCurrentAndTargetValue (mixSmoothed.getCurrentValue());
        outputGainSmoothed.setCurrentAndTargetValue (outputGainSmoothed.getCurrentValue());
        nullCoreMixSmoothed.setCurrentAndTargetValue (nullCoreMixSmoothed.getCurrentValue());
        rateHzSmoothed.setCurrentAndTargetValue (rateHzSmoothed.getCurrentValue());
        autoGainAmountSmoothed.setCurrentAndTargetValue (autoGainAmountSmoothed.getCurrentValue());
        stereoPreserveSmoothed.setCurrentAndTargetValue (stereoPreserveSmoothed.getCurrentValue());
        softBypassSmoothed.setCurrentAndTargetValue (softBypassSmoothed.getCurrentValue());
        monoPreviewSmoothed.setCurrentAndTargetValue (monoPreviewSmoothed.getCurrentValue());
        for (auto* smoother : { &backAttenSmoothed, &backCutoffSmoothed,
                                &bassAnchorHzSmoothed, &bassAmountSmoothed })
            smoother->setCurrentAndTargetValue (smoother->getCurrentValue());

        uiThetaA.store (0.0f, std::memory_order_relaxed);
        uiThetaB.store ((float) orbitmath::pi, std::memory_order_relaxed);
        uiCentroidX.store (0.0f, std::memory_order_relaxed);
        uiCentroidZ.store (0.0f, std::memory_order_relaxed);
        uiCentroidDistance.store (0.0f, std::memory_order_relaxed);
        uiOutputRms.store (0.0f, std::memory_order_relaxed);
        uiCorrelation.store (1.0f, std::memory_order_relaxed);
        uiPhaseA.store (0.0, std::memory_order_relaxed);
        uiPhi.store ((float) orbitmath::pi, std::memory_order_relaxed);

        corrDryPowState = 0.0f;
        corrWetPowState = 0.0f;
        corrCrossState = 0.0f;
        sumDry = sumWet = sumCross = 0.0;
        numAccumulated = 0;

        meterLL = meterRR = meterLR = 0.0;
        uiPeakL.store (0.0f, std::memory_order_relaxed);
        uiPeakR.store (0.0f, std::memory_order_relaxed);
    }

    namespace
    {
        /**
         * Falls back to a safe default for any non-finite value. A host that
         * ever automates a parameter to NaN/Inf (malformed automation data, a
         * buggy upstream plugin corrupting shared state, etc.) would otherwise
         * latch thetaA/thetaB - which depend only on rateHz, not audio - to
         * NaN permanently, since nothing else in the engine would ever
         * overwrite them back to a finite value.
         */
        float sanitizeParam (float value, float fallback) noexcept
        {
            return std::isfinite (value) ? value : fallback;
        }

        /**
         * Silences non-finite samples, and finite but absurd ones (beyond
         * +120 dBFS): squaring those overflows the running power estimates to
         * infinity, which they could never decay back from. Written so that a
         * NaN fails the comparison.
         */
        inline float sanitizeSample (float value) noexcept
        {
            return std::abs (value) <= 1.0e6f ? value : 0.0f;
        }
    }

    void HelixEngine::setParameters (const Parameters& p) noexcept
    {
        applyParameters (p, false);
    }

    void HelixEngine::primeParameters (const Parameters& p) noexcept
    {
        applyParameters (p, true);
    }

    void HelixEngine::applyParameters (const Parameters& p, bool snapImmediately) noexcept
    {
        // Signed: Direction reverses the orbit itself, in every phase mode,
        // and smoothing the signed value decelerates through zero on a flip.
        const float rateHz     = std::clamp (sanitizeParam (p.rateHz, 0.12f), 0.0f, 100.0f)
                               * (p.clockwise ? 1.0f : -1.0f);
        const float radius01   = sanitizeParam (p.radius01, 0.8f);
        const float depth01    = sanitizeParam (p.depth01, 0.55f);
        const float symmetry01 = sanitizeParam (p.symmetry01, 1.0f);
        const float twistMs    = sanitizeParam (p.twistMs, 5.0f);
        const float core01     = sanitizeParam (p.core01, 0.0f);
        const float mix01      = sanitizeParam (p.mix01, 0.35f);
        const float outputDb   = sanitizeParam (p.outputDb, 0.0f);
        const float stereoPreserve01 = std::clamp (sanitizeParam (p.stereoPreserve01, 0.0f), 0.0f, 1.0f);
        const float bassAnchorHz = std::clamp (sanitizeParam (p.bassAnchorHz, 20.0f), 20.0f, 500.0f);

        // Bass Anchor. At the range minimum ("Off") the amount fades to zero
        // and the splitter is then skipped altogether, so that state is
        // exactly - not approximately - the plugin without Bass Anchor.
        const bool bassEngaged = bassAnchorHz > 20.0f + 1.0e-3f;
        if (bassEngaged)
        {
            if (snapImmediately || (! bassActive && bassAmountSmoothed.getTargetValue() <= 0.0f))
            {
                // Waking up from Off: start at the requested frequency with
                // clean filter state; the amount's fade hides the settling.
                bassAnchorHzSmoothed.setCurrentAndTargetValue (bassAnchorHz);
                bassAnchorL.reset();
                bassAnchorR.reset();
            }
            else
            {
                bassAnchorHzSmoothed.setTargetValue (bassAnchorHz);
            }
        }

        // Character. Natural reproduces the exact fixed constants this engine
        // always used, by design.
        float backAttenDb = 4.0f, backCutoffHz = 5000.0f, backDelayMs = 8.0f;
        switch (juce::jlimit (0, 2, p.character))
        {
            case 1:  backAttenDb = 5.0f; backCutoffHz = 4000.0f; backDelayMs = 10.0f; break; // Vivid
            case 2:  backAttenDb = 6.5f; backCutoffHz = 3000.0f; backDelayMs = 14.0f; break; // Deep
            default: break;                                                                  // Natural
        }

        // The orbit moves the delays by itself; only the settings behind that
        // movement are followed here (see followDelaySettings()).
        delaysWanted = { std::clamp (twistMs, 0.0f, 20.0f), backDelayMs * std::clamp (depth01, 0.0f, 1.0f) };

        // Host transport, read once per block.
        currentPhaseMode = juce::jlimit (0, 2, p.phaseMode);
        currentStartPhaseDeg = std::isfinite (p.startPhaseDeg) ? p.startPhaseDeg : 0.0f;
        currentClockwise = p.clockwise;
        currentHostCycleBeats = std::isfinite (p.hostCycleBeats) && p.hostCycleBeats > 0.0
                               ? p.hostCycleBeats : 4.0;
        currentHostPpqPosition = std::isfinite (p.hostPpqPosition) ? p.hostPpqPosition : 0.0;
        currentHostBeatsPerSecond = std::isfinite (p.hostBeatsPerSecond) ? p.hostBeatsPerSecond : 0.0;
        currentHostHasPpq = p.hostHasPpq && std::isfinite (p.hostPpqPosition);
        currentHostIsPlaying = p.hostIsPlaying;

        const float autoGainAmount = p.autoGain ? 1.0f : 0.0f;
        const float nullCoreAmount = p.nullCore ? 1.0f : 0.0f;
        const float outputGain = dbToGain (outputDb);
        const float softBypassAmount = p.softBypass ? 1.0f : 0.0f;
        const float monoPreviewAmount = p.monoPreview ? 1.0f : 0.0f;

        if (snapImmediately)
        {
            // Called once right after prepare(): every SmoothedValue defaults to
            // a current value of 0, so without this every parameter - including
            // Output and Mix - would audibly ramp in from silence over the
            // first 50-120ms after every prepareToPlay() (plugin load, sample
            // rate change), regardless of what the host had them set to.
            rateHzSmoothed.setCurrentAndTargetValue (rateHz);
            autoGainAmountSmoothed.setCurrentAndTargetValue (autoGainAmount);
            radiusSmoothed.setCurrentAndTargetValue (radius01);
            depthSmoothed.setCurrentAndTargetValue (depth01);
            symmetrySmoothed.setCurrentAndTargetValue (symmetry01);
            delays = delaysWanted;
            coreSmoothed.setCurrentAndTargetValue (core01);
            mixSmoothed.setCurrentAndTargetValue (mix01);
            outputGainSmoothed.setCurrentAndTargetValue (outputGain);
            nullCoreMixSmoothed.setCurrentAndTargetValue (nullCoreAmount);
            stereoPreserveSmoothed.setCurrentAndTargetValue (stereoPreserve01);
            softBypassSmoothed.setCurrentAndTargetValue (softBypassAmount);
            monoPreviewSmoothed.setCurrentAndTargetValue (monoPreviewAmount);
            backAttenSmoothed.setCurrentAndTargetValue (backAttenDb);
            backCutoffSmoothed.setCurrentAndTargetValue (backCutoffHz);
            bassAmountSmoothed.setCurrentAndTargetValue (bassEngaged ? 1.0f : 0.0f);
            controlsPrimed = false;
        }
        else
        {
            rateHzSmoothed.setTargetValue (rateHz);
            autoGainAmountSmoothed.setTargetValue (autoGainAmount);
            radiusSmoothed.setTargetValue (radius01);
            depthSmoothed.setTargetValue (depth01);
            symmetrySmoothed.setTargetValue (symmetry01);
            coreSmoothed.setTargetValue (core01);
            mixSmoothed.setTargetValue (mix01);
            outputGainSmoothed.setTargetValue (outputGain);
            nullCoreMixSmoothed.setTargetValue (nullCoreAmount);
            stereoPreserveSmoothed.setTargetValue (stereoPreserve01);
            softBypassSmoothed.setTargetValue (softBypassAmount);
            monoPreviewSmoothed.setTargetValue (monoPreviewAmount);
            backAttenSmoothed.setTargetValue (backAttenDb);
            backCutoffSmoothed.setTargetValue (backCutoffHz);
            bassAmountSmoothed.setTargetValue (bassEngaged ? 1.0f : 0.0f);
        }

        uiNullCoreOn.store (p.nullCore, std::memory_order_relaxed);
    }

    void HelixEngine::readSmoothers (int samplesToAdvance) noexcept
    {
        geometry.radius       = radiusSmoothed.skip (samplesToAdvance);
        geometry.depth        = depthSmoothed.skip (samplesToAdvance);
        geometry.symmetry     = symmetrySmoothed.skip (samplesToAdvance);
        geometry.core         = coreSmoothed.skip (samplesToAdvance);
        geometry.mix          = mixSmoothed.skip (samplesToAdvance);
        geometry.output       = outputGainSmoothed.skip (samplesToAdvance);
        geometry.nullCore     = nullCoreMixSmoothed.skip (samplesToAdvance);
        geometry.autoGain     = autoGainAmountSmoothed.skip (samplesToAdvance);
        geometry.preserve     = stereoPreserveSmoothed.skip (samplesToAdvance);
        geometry.bypass       = softBypassSmoothed.skip (samplesToAdvance);
        geometry.mono         = monoPreviewSmoothed.skip (samplesToAdvance);
        geometry.bass         = bassAmountSmoothed.skip (samplesToAdvance);
        geometry.backAttenDb  = backAttenSmoothed.skip (samplesToAdvance);
        geometry.backCutoffHz = backCutoffSmoothed.skip (samplesToAdvance);
        rateHzSmoothed.skip (samplesToAdvance);

        const float bassHz = bassAnchorHzSmoothed.skip (samplesToAdvance);
        if (geometry.bass > 0.0f)
        {
            bassAnchorL.setCrossoverHz (bassHz);
            bassAnchorR.setCrossoverHz (bassHz);
        }
    }

    HelixEngine::ControlFrame HelixEngine::computeControls() const noexcept
    {
        ControlFrame c {};
        const auto& g = geometry;

        // --- Strand positions: depth cues and pan ---------------------------------
        const auto behindA = (float) orbitmath::backAmount (thetaA);
        const auto behindB = (float) orbitmath::backAmount (thetaB);
        const float backA = behindA * g.depth;
        const float backB = behindB * g.depth;

        c[backGainA] = dbToGain (-g.backAttenDb * backA);
        c[backGainB] = dbToGain (-g.backAttenDb * backB);
        c[coefficientA] = lowPassA.coefficientFor (frontCutoffHz + (g.backCutoffHz - frontCutoffHz) * backA);
        c[coefficientB] = lowPassB.coefficientFor (frontCutoffHz + (g.backCutoffHz - frontCutoffHz) * backB);

        const float delayMsA = delays.backMs * behindA;
        const float delayMsB = delays.backMs * behindB + delays.twistMs;
        const float samplesPerMs = 0.001f * (float) sampleRate;
        c[delaySamplesA] = delayMsA * samplesPerMs;
        c[delaySamplesB] = delayMsB * samplesPerMs;

        const auto panA = orbitmath::equalPowerPan ((double) g.radius * std::sin (thetaA));
        const auto panB = orbitmath::equalPowerPan ((double) g.radius * std::sin (thetaB));

        // --- Wet level matching ---------------------------------------------------
        // Deterministic (not signal-following, so it cannot pump): predict the
        // orbit's gain purely from the current geometry and cancel it, so
        // moving Mix does not change the perceived loudness.
        //
        // Each channel carries three copies of the same source at different
        // delays: strand A (delayed dA), strand B (delayed dB) and the Core
        // signal (undelayed). Copies at a similar delay add in AMPLITUDE;
        // once their delays differ by more than a few ms they add in POWER.
        // So sum the powers plus the pairwise cross terms, each weighted by a
        // coherence factor from that pair's delay difference:
        //
        //   P = SUM(gi^2) + 2 * SUM over i<j of gi*gj*coherence(|di - dj|)
        //
        // Getting the Core cross terms right matters: Core is undelayed, so it
        // sums coherently with whichever strand is currently near zero delay.
        const auto coherence = [] (float deltaMs) { return std::exp (-std::abs (deltaMs) / 4.0f); };
        const float cAB = coherence (delayMsA - delayMsB);
        const float cAC = coherence (delayMsA);
        const float cBC = coherence (delayMsB);

        // NULL CORE takes the Core signal out again, so it must not count here.
        const float core = g.core * (1.0f - g.nullCore);

        const auto channelPower = [&] (double panGainA, double panGainB)
        {
            const float a = strandGain * c[backGainA] * (float) panGainA;
            const float b = strandGain * c[backGainB] * (float) panGainB;
            return a * a + b * b + core * core
                 + 2.0f * (a * b * cAB + a * core * cAC + b * core * cBC);
        };

        // Reference: a coherent unit input has dry power 1^2 + 1^2 = 2 across the pair.
        const float wetPower = channelPower (panA.left, panB.left) + channelPower (panA.right, panB.right);
        const float makeupTarget = wetPower > 1.0e-9f
                                 ? std::clamp (std::sqrt (2.0f / wetPower), 1.0f / maxWetMakeupGain, maxWetMakeupGain)
                                 : 1.0f;
        const float makeup = 1.0f + (makeupTarget - 1.0f) * g.autoGain;

        // The makeup applies to the orbit (strands + Core) and to nothing
        // else, because the orbit is what the prediction above describes. The
        // Stereo Preserve bed and the Bass Anchor low band are undelayed,
        // unpanned copies already sitting at unity gain relative to Dry;
        // scaling them too - as this once did - boosted the anchored bass by
        // up to 6 dB. See ADR-016. NULL CORE is deliberately NOT compensated:
        // it is meant to be able to almost vanish in mono.
        c[strandAToL] = (float) panA.left  * strandGain * makeup;
        c[strandAToR] = (float) panA.right * strandGain * makeup;
        c[strandBToL] = (float) panB.left  * strandGain * makeup;
        c[strandBToR] = (float) panB.right * strandGain * makeup;
        c[coreGain]   = g.core * makeup;
        c[bedGain]    = g.preserve;
        c[bassAmount] = g.bass;
        c[nullCoreControl] = g.nullCore;

        // --- Correlation-aware Mix Law ---------------------------------------------
        // The equal-power Dry/Wet law is calibrated for UNCORRELATED Dry/Wet:
        // gD^2 + gW^2 == 1 always. When Dry and Wet are correlated (e.g. high
        // Core, low Radius/Depth) they add partially in amplitude instead,
        // audible as a loudness bump around Mix 50%. Slowly tracking that
        // correlation and cancelling exactly the resulting power error removes
        // the bump. At Mix 0% or 100% one gain is 0, so the correction is
        // exactly a no-op there whatever rho is - which keeps "Mix 0% == Dry"
        // and the NULL CORE / mono-cancellation invariants exact.
        const float corrDenom = std::sqrt (std::max (corrDryPowState * corrWetPowState, 0.0f));
        // Undefined when either side is silent: 0 (uncorrelated) reduces
        // predictedPower to 1, i.e. the plain equal-power law.
        const float rho = corrDenom > 1.0e-9f ? std::clamp (corrCrossState / corrDenom, -1.0f, 1.0f) : 0.0f;

        const auto dryWet = equalPowerMix (g.mix);
        const float predictedPower = dryWet.dry * dryWet.dry + dryWet.wet * dryWet.wet
                                   + 2.0f * rho * dryWet.dry * dryWet.wet;
        const float maxMixLawGain = dbToGain (maxMixLawCorrectionDb);
        const float normalizer = predictedPower > 1.0e-9f
                               ? std::clamp (1.0f / std::sqrt (predictedPower), 1.0f / maxMixLawGain, maxMixLawGain)
                               : 1.0f;
        // Gated by the same Auto Gain toggle as the makeup above - one "keep
        // loudness consistent" switch from the user's perspective.
        const float mixGain = (1.0f + (normalizer - 1.0f) * g.autoGain) * g.output;

        c[dryGain] = dryWet.dry * mixGain;
        c[wetGain] = dryWet.wet * mixGain;
        c[bypassAmount] = g.bypass;
        c[monoAmount]   = g.mono;
        return c;
    }

    void HelixEngine::updateMixLawEstimate() noexcept
    {
        if (numAccumulated == 0)
            return;

        const float coefficient = numAccumulated == controlInterval
                                ? corrCoefficient
                                : std::pow (corrCoefficient, (float) numAccumulated / (float) controlInterval);
        const double invN = 1.0 / (double) numAccumulated;
        const auto follow = [&] (float& state, double sum)
        {
            const float mean = (float) (sum * invN);
            state = mean + coefficient * (state - mean);
        };

        follow (corrDryPowState, sumDry);
        follow (corrWetPowState, sumWet);
        follow (corrCrossState,  sumCross);
        sumDry = sumWet = sumCross = 0.0;
        numAccumulated = 0;
    }

    /**
     * Where the song position puts strand B. With Symmetry below 100% it turns
     * at a slightly different rate; deriving that drift from the position too
     * makes every pass and every bounce identical, not just strand A's part.
     */
    double HelixEngine::hostThetaB() const noexcept
    {
        const double symmetry = (double) symmetrySmoothed.getCurrentValue();
        const double drift = symmetry < symmetryLockThreshold
                           ? orbitmath::rateDifferenceFactor (symmetry, maxRateDifference) : 0.0;
        const double turns = hostTurns * (1.0 + drift);
        return orbitmath::wrapTwoPi ((turns - std::floor (turns)) * orbitmath::twoPi + orbitmath::pi);
    }

    void HelixEngine::jumpOrbitTo (double newThetaA, double newThetaB) noexcept
    {
        const double delta = orbitmath::shortestAngleDelta (thetaA, newThetaA);

        thetaA = orbitmath::wrapTwoPi (newThetaA);
        phaseAccumA = std::fmod (phaseAccumA + delta, phaseModulus);
        const double deltaB = orbitmath::shortestAngleDelta (thetaB, newThetaB);
        thetaB = orbitmath::wrapTwoPi (newThetaB);
        resyncSamplesRemaining = 0;

        // Any interval in progress was heading for the old position.
        samplesLeftInInterval = 0;
        intervalStepA = 0.0;
        intervalStepPhi = 0.0;

        // With nothing audible in flight - the usual case when a transport
        // starts - there is nothing to click, so switch hard. That makes the
        // very first sample of a bounce independent of where the orbit
        // happened to be idling beforehand.
        const bool audible = controlsPrimed && corrWetPowState > 1.0e-9f
                          && std::max (std::abs (delta), std::abs (deltaB)) > 1.0e-6;
        if (! audible)
        {
            controlsPrimed = false;
            ghostRemaining = olderGhostRemaining = 0;
            return;
        }

        beginGhostCrossfade();
    }

    void HelixEngine::beginGhostCrossfade() noexcept
    {
        olderGhost = ghost;
        olderGhostRemaining = ghostRemaining;
        ghost = current;
        ghostRemaining = ghostTotal;

        // Only the orbit's own controls jump (under the ghost's crossfade);
        // everything else, e.g. a Mix ramp, carries on from where it is. Core
        // is included because the wet makeup depends on the delays.
        const auto fresh = computeControls();
        std::copy (fresh.begin(), fresh.begin() + (int) coreGain + 1, current.begin());
    }

    void HelixEngine::followDelaySettings() noexcept
    {
        const float twistError = delaysWanted.twistMs - delays.twistMs;
        const float backError  = delaysWanted.backMs - delays.backMs;

        if (std::max (std::abs (twistError), std::abs (backError)) > delayJumpThresholdMs)
        {
            // While an earlier crossfade is still running, hold still; the
            // next one then covers everything that changed meanwhile.
            if (ghostRemaining == 0)
            {
                delays = delaysWanted;
                beginGhostCrossfade();
            }
            return;
        }

        const float glide = delayGlideMsPerSecond * (float) controlInterval / (float) sampleRate;
        delays.twistMs += std::clamp (twistError, -glide, glide);
        delays.backMs  += std::clamp (backError, -glide, glide);
    }

    void HelixEngine::beginBlockTransport() noexcept
    {
        const bool playbackStarted = currentHostIsPlaying && ! wasHostPlaying;
        wasHostPlaying = currentHostIsPlaying;
        hostLockActive = currentPhaseMode == 2 && currentHostIsPlaying && currentHostHasPpq;

        const double direction = currentClockwise ? 1.0 : -1.0;

        if (currentPhaseMode == 1 && playbackStarted) // Retrigger
        {
            symmetryLocked = true;
            const double start = direction * (double) currentStartPhaseDeg * orbitmath::pi / 180.0;
            jumpOrbitTo (start, start + orbitmath::pi);
        }
        else if (hostLockActive)
        {
            // phase = 2*pi * fract(direction * (ppq - startPhaseBeats) / cycleBeats)
            const double phaseOffsetBeats = ((double) currentStartPhaseDeg / 360.0) * currentHostCycleBeats;
            const double cycles = direction * (currentHostPpqPosition - phaseOffsetBeats) / currentHostCycleBeats;
            const double blockStartTheta = orbitmath::wrapTwoPi ((cycles - std::floor (cycles)) * orbitmath::twoPi);

            hostIncrement = currentHostBeatsPerSecond > 0.0
                          ? orbitmath::angularIncrement (direction * currentHostBeatsPerSecond / currentHostCycleBeats, sampleRate)
                          : orbitmath::angularIncrement ((double) rateHzSmoothed.getCurrentValue(), sampleRate);

            // thetaA describes the end of the interval in progress, which may
            // reach into this block, so compare like with like.
            hostTheta = blockStartTheta + hostIncrement * (double) samplesLeftInInterval;
            hostTurns = cycles + hostIncrement * (double) samplesLeftInInterval / orbitmath::twoPi;
            const double error = std::abs (orbitmath::shortestAngleDelta (thetaA, hostTheta));

            if (playbackStarted || (error > jumpThreshold && olderGhostRemaining == 0))
            {
                hostTheta = blockStartTheta;
                hostTurns = cycles;
                symmetryLocked = symmetrySmoothed.getCurrentValue() >= (float) symmetryLockThreshold;
                jumpOrbitTo (blockStartTheta, hostThetaB());
            }
        }
    }

    void HelixEngine::advanceStrandB (double orbitStep, double sharedStep) noexcept
    {
        // orbitStep is scaled by B's own rate; sharedStep (Host Lock's
        // correction) moves both strands alike, so it never disturbs their
        // relative phase.
        if (geometry.symmetry < (float) symmetryLockThreshold)
        {
            symmetryLocked = false;
            resyncSamplesRemaining = 0; // force a fresh error capture next time we relock
            const double diff = orbitmath::rateDifferenceFactor ((double) geometry.symmetry, maxRateDifference);
            if (hostLockActive)
            {
                // The drift belongs to the song position. Turning Symmetry
                // mid-song moves that target a long way, so approach it slowly
                // enough not to bend the pitch.
                thetaB = orbitmath::wrapTwoPi (thetaB + orbitStep * (1.0 + diff)
                                               + orbitmath::shortestAngleDelta (thetaB, hostThetaB()) * (1.0 - hostDriftDecay));
                return;
            }
            thetaB = orbitmath::wrapTwoPi (thetaB + orbitStep * (1.0 + diff) + sharedStep);
            return;
        }

        const double desired = orbitmath::wrapTwoPi (thetaA + orbitmath::pi);

        if (! symmetryLocked)
        {
            // Just transitioned from drifting to locked: capture the current
            // error once and ramp it to zero linearly over a fixed, bounded
            // duration, so the resync reliably completes within the target
            // window instead of trailing off exponentially forever.
            if (resyncSamplesRemaining <= 0)
            {
                resyncStartError = orbitmath::shortestAngleDelta (thetaB + orbitStep + sharedStep, desired);
                resyncSamplesRemaining = resyncSamplesTotal;
            }

            resyncSamplesRemaining -= controlInterval;
            if (resyncSamplesRemaining > 0)
            {
                const double fraction = (double) resyncSamplesRemaining / (double) resyncSamplesTotal;
                thetaB = orbitmath::wrapTwoPi (desired - resyncStartError * fraction);
                return;
            }

            symmetryLocked = true;
        }

        thetaB = desired;
    }

    void HelixEngine::beginControlInterval() noexcept
    {
        updateMixLawEstimate();

        if (! controlsPrimed)
        {
            readSmoothers (0);
            current = computeControls();
            controlsPrimed = true;
        }

        followDelaySettings();
        readSmoothers (controlInterval);

        // --- Orbit angles at the end of this interval ------------------------------
        double orbitStep, correction = 0.0;
        if (hostLockActive)
        {
            // Follow the host's own tempo inside the block, and let any
            // remaining error decay with a fixed time constant. Being the
            // exact solution of that decay it cannot overshoot, whatever the
            // host's block size.
            orbitStep = hostIncrement * (double) controlInterval;
            correction = orbitmath::shortestAngleDelta (thetaA, hostTheta) * (1.0 - hostLockDecay);
        }
        else
        {
            orbitStep = orbitmath::angularIncrement ((double) rateHzSmoothed.getCurrentValue(), sampleRate)
                      * (double) controlInterval;
        }

        const double phiBefore = thetaB - thetaA;
        thetaA = orbitmath::wrapTwoPi (thetaA + orbitStep + correction);
        phaseAccumA = std::fmod (phaseAccumA + orbitStep + correction, phaseModulus);
        advanceStrandB (orbitStep, correction);
        if (hostLockActive)
        {
            hostTheta += orbitStep;
            hostTurns += orbitStep / orbitmath::twoPi;
        }

        intervalStepA = orbitStep + correction;
        intervalStepPhi = orbitmath::shortestAngleDelta (phiBefore, thetaB - thetaA);

        // --- Interpolation targets ---------------------------------------------------
        target = computeControls();
        for (std::size_t i = 0; i < target.size(); ++i)
            step[i] = (target[i] - current[i]) * (1.0f / (float) controlInterval);

        bassActive = current[bassAmount] > 0.0f || target[bassAmount] > 0.0f;
        samplesLeftInInterval = controlInterval;
    }

    void HelixEngine::renderSpan (float* outL, float* outR, bool stereoIn, int numSamples) noexcept
    {
        auto c = current;

        for (int n = 0; n < numSamples; ++n)
        {
            for (std::size_t i = 0; i < c.size(); ++i)
                c[i] += step[i];

            // Sanitized at the single point audio enters the engine: the
            // filters below are recursive, so a single non-finite input sample
            // would otherwise latch their state to NaN forever.
            const float dryL = sanitizeSample (outL[n]);
            const float dryR = stereoIn ? sanitizeSample (outR[n]) : dryL;

            // --- Bass Anchor: low band bypasses the orbit, high band feeds it -----
            float lowL = 0.0f, lowR = 0.0f;
            if (bassActive)
            {
                lowL = bassAnchorL.processSample (dryL).low * c[bassAmount];
                lowR = bassAnchorR.processSample (dryR).low * c[bassAmount];
            }
            const float orbitInL = dryL - lowL;
            const float orbitInR = dryR - lowR;

            // --- Stereo Preserve: Mid orbit + a separate Side "bed" -------------
            // Both strands and Core are fed from Mid ONLY, always, so the
            // orbit's energy is exactly balanced between Strand A and Strand B
            // whatever the input's L/R balance is. The input's Side comes back
            // as a separate, non-orbiting bed, restoring width without
            // coupling either strand's loudness to that balance. See ADR-004.
            const float mid = 0.5f * (orbitInL + orbitInR);
            const float bed = 0.5f * (orbitInL - orbitInR) * c[bedGain];

            // --- Strands ---------------------------------------------------------
            float gainA = c[backGainA], gainB = c[backGainB];
            float poleA = c[coefficientA], poleB = c[coefficientB];
            float core = c[coreGain];
            float ghostMix = 0.0f, olderMix = 0.0f;
            if (ghostRemaining > 0)
            {
                ghostMix = (float) --ghostRemaining / (float) ghostTotal;
                if (olderGhostRemaining > 0)
                    olderMix = (float) --olderGhostRemaining / (float) ghostTotal;

                const auto fade = [&] (float& value, Control index)
                {
                    const float old = ghost[index] + (olderGhost[index] - ghost[index]) * olderMix;
                    value += (old - value) * ghostMix;
                };
                fade (gainA, backGainA);
                fade (gainB, backGainB);
                fade (poleA, coefficientA);
                fade (poleB, coefficientB);
                fade (core, coreGain);
            }

            lowPassA.setCoefficient (poleA);
            lowPassB.setCoefficient (poleB);
            delayA.push (lowPassA.processSample (mid * gainA));
            delayB.push (lowPassB.processSample (mid * gainB));

            const float a = delayA.read (c[delaySamplesA]);
            const float b = delayB.read (c[delaySamplesB]);
            float wetL = a * c[strandAToL] + b * c[strandBToL];
            float wetR = a * c[strandAToR] + b * c[strandBToR];

            if (ghostMix > 0.0f)
            {
                const auto readFrame = [&] (const ControlFrame& frame, float& left, float& right)
                {
                    const float tapA = delayA.read (frame[delaySamplesA]);
                    const float tapB = delayB.read (frame[delaySamplesB]);
                    left  = tapA * frame[strandAToL] + tapB * frame[strandBToL];
                    right = tapA * frame[strandAToR] + tapB * frame[strandBToR];
                };

                float oldL, oldR;
                readFrame (ghost, oldL, oldR);
                if (olderMix > 0.0f)
                {
                    float olderL, olderR;
                    readFrame (olderGhost, olderL, olderR);
                    oldL += (olderL - oldL) * olderMix;
                    oldR += (olderR - oldR) * olderMix;
                }
                wetL += (oldL - wetL) * ghostMix;
                wetR += (oldR - wetR) * ghostMix;
            }

            // --- Core, bed, anchored bass, then NULL CORE over the whole Wet ------
            wetL += mid * core + bed + lowL;
            wetR += mid * core - bed + lowR;

            const float removedMid = 0.5f * (wetL + wetR) * c[nullCoreControl];
            wetL -= removedMid;
            wetR -= removedMid;

            sumDry   += (double) (dryL * dryL + dryR * dryR);
            sumWet   += (double) (wetL * wetL + wetR * wetR);
            sumCross += (double) (dryL * wetL + dryR * wetR);

            // --- Dry/Wet mix and output trim (both folded into these gains) -------
            float finalL = c[dryGain] * dryL + c[wetGain] * wetL;
            float finalR = c[dryGain] * dryR + c[wetGain] * wetR;

            // --- Soft Bypass, then Mono Preview -----------------------------------
            // Bypass comes after the output trim, so a full bypass is exactly
            // the input; nothing upstream branches on it, so the orbit keeps
            // running underneath (ADR-008). Mono Preview comes last, so it
            // previews whatever is actually being heard (ADR-009).
            finalL += (dryL - finalL) * c[bypassAmount];
            finalR += (dryR - finalR) * c[bypassAmount];

            const float monoSum = 0.5f * (finalL + finalR);
            finalL += (monoSum - finalL) * c[monoAmount];
            finalR += (monoSum - finalR) * c[monoAmount];

            outL[n] = finalL;
            outR[n] = finalR;
        }

        numAccumulated += numSamples;
        samplesLeftInInterval -= numSamples;
        // Land exactly on the target, so rounding can never accumulate.
        current = samplesLeftInInterval == 0 ? target : c;
    }

    void HelixEngine::process (juce::AudioBuffer<float>& buffer, int numInputChannels) noexcept
    {
        // See the comment on process() in the header: leaving the buffer
        // untouched is a safe pass-through for situations that should never
        // occur in the first place.
        const int numSamples = buffer.getNumSamples();
        if (! isPrepared || numSamples <= 0 || buffer.getNumChannels() < 2)
            return;

        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        const bool stereoIn = numInputChannels >= 2;

        beginBlockTransport();

        for (int position = 0; position < numSamples;)
        {
            if (samplesLeftInInterval == 0)
                beginControlInterval();

            const int span = juce::jmin (samplesLeftInInterval, numSamples - position);
            renderSpan (left + position, right + position, stereoIn, span);
            position += span;
        }

        publishVisualState();
        publishMeters (buffer);
    }

    void HelixEngine::publishVisualState() noexcept
    {
        // The angles describe the end of the current interval; step back to
        // the sample that was actually rendered last.
        const double ahead = (double) samplesLeftInInterval / (double) controlInterval;
        const double nowA = orbitmath::wrapTwoPi (thetaA - intervalStepA * ahead);
        const double phi  = orbitmath::wrapTwoPi (thetaB - thetaA - intervalStepPhi * ahead);
        const double nowB = orbitmath::wrapTwoPi (nowA + phi);

        const auto centroid = orbitmath::computeCentroid (orbitmath::computePosition (nowA, geometry.radius),
                                                          orbitmath::computePosition (nowB, geometry.radius));

        uiThetaA.store ((float) nowA, std::memory_order_relaxed);
        uiThetaB.store ((float) nowB, std::memory_order_relaxed);
        uiRadius.store (geometry.radius, std::memory_order_relaxed);
        uiCentroidX.store ((float) centroid.x, std::memory_order_relaxed);
        uiCentroidZ.store ((float) centroid.z, std::memory_order_relaxed);
        uiCentroidDistance.store ((float) centroid.distance, std::memory_order_relaxed);
        uiSymmetry.store (geometry.symmetry, std::memory_order_relaxed);
        uiPhaseA.store (phaseAccumA - intervalStepA * ahead, std::memory_order_relaxed);
        uiPhi.store ((float) phi, std::memory_order_relaxed);
    }

    void HelixEngine::publishMeters (const juce::AudioBuffer<float>& buffer) noexcept
    {
        const int numSamples = buffer.getNumSamples();
        const auto* left  = buffer.getReadPointer (0);
        const auto* right = buffer.getReadPointer (1);

        double sumLL = 0.0, sumRR = 0.0, sumLR = 0.0;
        float peakL = 0.0f, peakR = 0.0f;
        for (int n = 0; n < numSamples; ++n)
        {
            const double l = left[n], r = right[n];
            sumLL += l * l;
            sumRR += r * r;
            sumLR += l * r;
            peakL = std::max (peakL, std::abs (left[n]));
            peakR = std::max (peakR, std::abs (right[n]));
        }

        const double invN = 1.0 / (double) numSamples;
        const float rms = (float) std::sqrt (0.5 * (sumLL + sumRR) * invN);
        uiOutputRms.store (std::isfinite (rms) ? rms : 0.0f, std::memory_order_relaxed);

        // The editor takes and clears these. A race can at worst cost one
        // block of a meter's peak hold.
        uiPeakL.store (std::max (peakL, uiPeakL.load (std::memory_order_relaxed)), std::memory_order_relaxed);
        uiPeakR.store (std::max (peakR, uiPeakR.load (std::memory_order_relaxed)), std::memory_order_relaxed);

        // Normalised L/R correlation: +1 mono, 0 uncorrelated, -1 out of phase.
        // Averaged over ~100ms, so the reading means the same thing at a 32-
        // sample block as at a 4096-sample one. Undefined for silence, so hold
        // at +1 (mono-safe) rather than dividing by zero.
        const double keep = std::exp (-(double) numSamples / (0.1 * sampleRate));
        const auto follow = [&] (double& state, double sum) { state = sum * invN + keep * (state - sum * invN); };
        follow (meterLL, sumLL);
        follow (meterRR, sumRR);
        follow (meterLR, sumLR);

        const double denom = std::sqrt (meterLL * meterRR);
        const float correlation = denom > 1.0e-12 ? (float) std::clamp (meterLR / denom, -1.0, 1.0) : 1.0f;
        uiCorrelation.store (std::isfinite (correlation) ? correlation : 1.0f, std::memory_order_relaxed);
    }

    HelixEngine::VisualState HelixEngine::getVisualState() const noexcept
    {
        VisualState state;
        state.thetaA = uiThetaA.load (std::memory_order_relaxed);
        state.thetaB = uiThetaB.load (std::memory_order_relaxed);
        state.radius01 = uiRadius.load (std::memory_order_relaxed);
        state.centroidX = uiCentroidX.load (std::memory_order_relaxed);
        state.centroidZ = uiCentroidZ.load (std::memory_order_relaxed);
        state.centroidDistance = uiCentroidDistance.load (std::memory_order_relaxed);
        state.nullCoreOn = uiNullCoreOn.load (std::memory_order_relaxed);
        state.symmetry01 = uiSymmetry.load (std::memory_order_relaxed);
        state.outputRms = uiOutputRms.load (std::memory_order_relaxed);
        state.correlation = uiCorrelation.load (std::memory_order_relaxed);
        state.phaseA = uiPhaseA.load (std::memory_order_relaxed);
        state.phi = uiPhi.load (std::memory_order_relaxed);
        return state;
    }
}
