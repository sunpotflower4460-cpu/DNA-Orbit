#include "HelixEngine.h"

#include <algorithm>
#include <cmath>

namespace dnaorbit::dsp
{
    namespace
    {
        /**
         * Hosts do hand over NaN (malformed automation, a buggy plugin before
         * this one); the position and the delay lines would keep it forever.
         */
        template <typename T>
        T finiteOr (T value, T fallback) noexcept { return std::isfinite (value) ? value : fallback; }

        /** Silences non-finite samples and absurd ones, beyond +120 dBFS. A NaN fails the comparison. */
        float sanitizeSample (float value) noexcept { return std::abs (value) <= 1.0e6f ? value : 0.0f; }

        double clampedOr (double value, double low, double high, double fallback) noexcept
        {
            return std::clamp (finiteOr (value, fallback), low, high);
        }
    }

    void HelixEngine::prepare (double newSampleRate, int, int)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        interval = sampleRate > 100000.0 ? 256 : sampleRate > 50000.0 ? 128 : 64;
        propagation.prepare (sampleRate, interval);

        for (auto* smoother : { &rateHz, &output, &levelMatch })
            smoother->reset (sampleRate, 0.05);
        for (auto* smoother : { &bypass, &mono })
            smoother->reset (sampleRate, 0.03);

        hostLockDecay = std::exp (-interval / (hostLockSeconds * sampleRate));
        speedDecay = std::exp (-interval / (0.05 * sampleRate));
        recentPeakDecay = (float) std::exp (-interval / (0.02 * sampleRate));

        for (auto* b : { &dryLeft, &dryRight, &wetLeft, &wetRight })
            b->assign ((std::size_t) interval, 0.0f);

        isPrepared = true;
        reset();
    }

    void HelixEngine::reset()
    {
        for (auto* smoother : { &rateHz, &output, &levelMatch, &bypass, &mono })
            smoother->setCurrentAndTargetValue (smoother->getTargetValue());
        speed = (double) rateHz.getCurrentValue();
        if (isPrepared)
            propagation.reset();

        samplesLeftInInterval = 0;
        intervalStep = 0.0;
        hostTurns = hostStep = 0.0;
        wasHostPlaying = hostLockActive = false;
        recentPeak = 0.0f;

        meterLL = meterRR = meterLR = 0.0;
        inputPower[0] = inputPower[1] = 0.0;
        uiTurns.store (0.0, std::memory_order_relaxed);
        for (auto& level : uiStrandLevel)
            level.store (0.0f, std::memory_order_relaxed);
        uiOutputRms.store (0.0f, std::memory_order_relaxed);
        uiCorrelation.store (1.0f, std::memory_order_relaxed);
        uiPeakL.store (0.0f, std::memory_order_relaxed);
        uiPeakR.store (0.0f, std::memory_order_relaxed);
    }

    // --- Parameters --------------------------------------------------------------------

    void HelixEngine::applyParameters (const Parameters& p, bool snap) noexcept
    {
        now = p;
        now.phaseMode = std::clamp (p.phaseMode, 0, 2);
        now.startPhaseDeg = finiteOr (p.startPhaseDeg, 0.0f);
        now.hostCycleBeats = std::isfinite (p.hostCycleBeats) && p.hostCycleBeats > 0.0 ? p.hostCycleBeats : 4.0;
        now.hostHasPpq = p.hostHasPpq && std::isfinite (p.hostPpqPosition);
        now.hostPpqPosition = finiteOr (p.hostPpqPosition, 0.0);
        now.hostBeatsPerSecond = std::max (0.0, finiteOr (p.hostBeatsPerSecond, 0.0));

        const HelixPropagation::Geometry real;
        auto& g = now.geometry;
        g.shape.strandAngle  = clampedOr (g.shape.strandAngle, 0.0, 180.0, real.shape.strandAngle);
        g.shape.pairsPerTurn = clampedOr (g.shape.pairsPerTurn, 4.0, 20.0, real.shape.pairsPerTurn);
        g.shape.rise         = clampedOr (g.shape.rise, 0.5, 8.0, real.shape.rise);
        g.radius      = clampedOr (g.radius, 0.2, 5.0, real.radius);
        g.trailTurns  = clampedOr (g.trailTurns, 0.2, 6.0, real.trailTurns);
        g.speedRatio  = clampedOr (g.speedRatio, 0.25, 5.0, real.speedRatio);
        g.entryTurns  = clampedOr (g.entryTurns, 0.0, 3.0, real.entryTurns);
        g.head        = clampedOr (g.head, 0.0, 1.0, real.head);
        g.headRadius  = clampedOr (g.headRadius, 0.05, 0.12, real.headRadius);
        propagation.setGeometry (g, snap);

        const auto set = [snap] (Smoothed& smoother, float value)
        {
            if (snap)
                smoother.setCurrentAndTargetValue (value);
            else
                smoother.setTargetValue (value);
        };
        // Signed: turning around slows down through zero.
        set (rateHz, std::clamp (finiteOr (p.rateHz, 0.0f), 0.0f, 100.0f) * (p.forwards ? 1.0f : -1.0f));
        set (output, std::pow (10.0f, std::clamp (finiteOr (p.outputDb, 0.0f), -100.0f, 24.0f) / 20.0f));
        set (levelMatch, p.autoGain ? 1.0f : 0.0f);
        set (bypass, p.softBypass ? 1.0f : 0.0f);
        set (mono, p.monoPreview ? 1.0f : 0.0f);
        if (snap)
            speed = (double) rateHz.getTargetValue();
    }

    // --- Where the listener is -------------------------------------------------------------

    void HelixEngine::jumpTo (double turns) noexcept
    {
        // With nothing audible, the usual case when a transport starts, switch
        // hard: the first sample of a bounce then does not depend on where the
        // listener happened to be idling beforehand.
        const bool silent = recentPeak < 1.0e-5f;
        if (silent)
        {
            samplesLeftInInterval = 0;
            speed = hostLockActive ? hostStep * sampleRate / interval : (double) rateHz.getCurrentValue();
        }
        propagation.jumpTo (turns, silent);
    }

    void HelixEngine::beginBlockTransport() noexcept
    {
        const bool playbackStarted = now.hostIsPlaying && ! wasHostPlaying;
        wasHostPlaying = now.hostIsPlaying;
        hostLockActive = now.phaseMode == 2 && now.hostIsPlaying && now.hostHasPpq;

        const double direction = now.forwards ? 1.0 : -1.0;
        const double startTurns = (double) now.startPhaseDeg / 360.0;

        if (now.phaseMode == 1 && playbackStarted)
        {
            jumpTo (direction * startTurns);
        }
        else if (hostLockActive)
        {
            const double here = direction * (now.hostPpqPosition / now.hostCycleBeats - startTurns);
            hostStep = (now.hostBeatsPerSecond > 0.0 ? direction * now.hostBeatsPerSecond / now.hostCycleBeats
                                                     : (double) rateHz.getCurrentValue())
                     * interval / sampleRate;

            // The propagation is heading for the end of the interval in
            // progress, which may reach into this block; compare like with like.
            hostTurns = here + hostStep * samplesLeftInInterval / interval;
            const double error = std::abs (hostTurns - propagation.position());
            if (playbackStarted || (error > jumpThresholdTurns && ! propagation.isCrossfading()))
            {
                jumpTo (recentPeak < 1.0e-5f ? here : hostTurns);
                hostTurns = here + hostStep * samplesLeftInInterval / interval;
            }
        }
    }

    void HelixEngine::beginControlInterval() noexcept
    {
        rateHz.skip (interval);
        double step = (double) rateHz.getCurrentValue() * interval / sampleRate;
        double wantedSpeed = (double) rateHz.getCurrentValue();
        if (hostLockActive)
        {
            // Any small error left decays with a fixed time constant, which
            // cannot overshoot whatever the host's block size is.
            const double error = hostTurns - propagation.position();
            step = hostStep + (std::abs (error) <= jumpThresholdTurns ? error * (1.0 - hostLockDecay) : 0.0);
            hostTurns += hostStep;
            wantedSpeed = hostStep * sampleRate / interval;
        }
        speed = wantedSpeed + (speed - wantedSpeed) * speedDecay;

        levelMatch.skip (interval);
        propagation.beginInterval (step, speed, levelMatch.getCurrentValue());
        intervalStep = step;
        samplesLeftInInterval = interval;
        recentPeak *= recentPeakDecay;
    }

    // --- Audio -------------------------------------------------------------------------------

    void HelixEngine::renderSpan (float* left, float* right, bool stereoIn, int numSamples) noexcept
    {
        for (int n = 0; n < numSamples; ++n)
        {
            const auto i = (std::size_t) n;
            dryLeft[i] = sanitizeSample (left[n]);
            dryRight[i] = stereoIn ? sanitizeSample (right[n]) : dryLeft[i];
            inputPower[0] += (double) (dryLeft[i] * dryLeft[i]);
            inputPower[1] += (double) (dryRight[i] * dryRight[i]);
        }

        propagation.render (dryLeft.data(), dryRight.data(), wetLeft.data(), wetRight.data(), numSamples);

        for (int n = 0; n < numSamples; ++n)
        {
            const auto i = (std::size_t) n;
            const float gain = output.getNextValue();
            float l = wetLeft[i] * gain, r = wetRight[i] * gain;
            recentPeak = std::max (recentPeak, std::max (std::abs (l), std::abs (r)));

            // After the output trim, so that a full bypass is exactly the input.
            const float dry = bypass.getNextValue();
            l += (dryLeft[i] - l) * dry;
            r += (dryRight[i] - r) * dry;

            const float fold = mono.getNextValue(), middle = 0.5f * (l + r);
            left[n]  = l + (middle - l) * fold;
            right[n] = r + (middle - r) * fold;
        }

        samplesLeftInInterval -= numSamples;
    }

    void HelixEngine::process (juce::AudioBuffer<float>& buffer, int numInputChannels) noexcept
    {
        const int numSamples = buffer.getNumSamples();
        if (! isPrepared || numSamples <= 0 || buffer.getNumChannels() < 2)
            return;

        beginBlockTransport();
        for (int position = 0; position < numSamples;)
        {
            if (samplesLeftInInterval == 0)
                beginControlInterval();

            const int span = std::min (samplesLeftInInterval, numSamples - position);
            renderSpan (buffer.getWritePointer (0, position), buffer.getWritePointer (1, position), numInputChannels >= 2, span);
            position += span;
        }

        uiTurns.store (propagation.position() - intervalStep * samplesLeftInInterval / interval, std::memory_order_relaxed);
        publishMeters (buffer);
    }

    // --- For the editor ------------------------------------------------------------------------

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
        uiOutputRms.store (finiteOr (rms, 0.0f), std::memory_order_relaxed);
        for (int strand = 0; strand < 2; ++strand)
        {
            uiStrandLevel[strand].store ((float) std::sqrt (inputPower[strand] * invN), std::memory_order_relaxed);
            inputPower[strand] = 0.0;
        }

        // The editor takes and clears these. A race can at worst cost one
        // block of a meter's peak hold.
        uiPeakL.store (std::max (peakL, uiPeakL.load (std::memory_order_relaxed)), std::memory_order_relaxed);
        uiPeakR.store (std::max (peakR, uiPeakR.load (std::memory_order_relaxed)), std::memory_order_relaxed);

        // Averaged over ~100ms, so the reading means the same thing at any
        // block size. Undefined for silence, so hold at +1 there.
        const double keep = std::exp (-(double) numSamples / (0.1 * sampleRate));
        const auto follow = [&] (double& state, double sum) { state = sum * invN + keep * (state - sum * invN); };
        follow (meterLL, sumLL);
        follow (meterRR, sumRR);
        follow (meterLR, sumLR);

        const double denom = std::sqrt (meterLL * meterRR);
        const float correlation = denom > 1.0e-12 ? (float) std::clamp (meterLR / denom, -1.0, 1.0) : 1.0f;
        uiCorrelation.store (finiteOr (correlation, 1.0f), std::memory_order_relaxed);
    }

    HelixEngine::VisualState HelixEngine::getVisualState() const noexcept
    {
        VisualState state;
        state.turns = uiTurns.load (std::memory_order_relaxed);
        for (int strand = 0; strand < 2; ++strand)
            state.strandLevel[strand] = uiStrandLevel[strand].load (std::memory_order_relaxed);
        state.outputRms = uiOutputRms.load (std::memory_order_relaxed);
        state.correlation = uiCorrelation.load (std::memory_order_relaxed);
        return state;
    }
}
