#pragma once

#include <algorithm>
#include <cmath>
#include "OrbitMath.h"

namespace dnaorbit::dsp
{
    /**
     * Splits one channel into a low band (Bass Anchor) and a high band (the
     * orbit's input) such that low + high == input EXACTLY - in magnitude AND
     * phase, at every frequency and every setting.
     *
     * That exactness is the whole point. The low band is mixed back in next to
     * the untouched Dry signal, so any phase rotation in the split turns into
     * cancellation. The 4th-order Linkwitz-Riley this replaces sums flat in
     * magnitude only: its sum is a 2nd-order ALLPASS whose phase passes
     * through -180 degrees at the crossover, so at the default settings the
     * plugin carved a -15 dB hole at 120 Hz into every bass line. See ADR-016.
     *
     * How: the low band is a phase-lean low-pass (the exact complement of a
     * Butterworth high-pass) followed by one extra pole at three times the
     * crossover, so it falls at 12 dB/oct and leaves the mids to the orbit;
     * the high band is defined as input - low, which makes the sum exact by
     * construction. No zero-latency split can be exact and also steep on both
     * sides: what this one gives up is a little bass leaking into the orbit
     * (about -19 dB at a third of the crossover).
     *
     * Implemented as a trapezoidal (TPT) state-variable filter: unlike a
     * direct-form biquad it stays click-free and stable while its cutoff is
     * modulated, and it keeps its precision at 20 Hz / 192 kHz in floats.
     */
    class BassSplitter
    {
    public:
        void prepare (double newSampleRate) noexcept
        {
            sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
            crossoverHz = -1.0f;
            setCrossoverHz (120.0f);
            reset();
        }

        void reset() noexcept
        {
            state1 = 0.0f;
            state2 = 0.0f;
            skirtState = 0.0f;
        }

        void setCrossoverHz (float hz) noexcept
        {
            const float clamped = std::clamp (hz, 10.0f, (float) (sampleRate * 0.45));
            if (std::abs (clamped - crossoverHz) < 1.0e-4f)
                return;

            crossoverHz = clamped;
            const float g = (float) std::tan (orbitmath::pi * (double) clamped / sampleRate);
            a1 = 1.0f / (1.0f + g * (g + damping));
            a2 = g * a1;
            a3 = g * a2;

            const float skirtHz = std::min (3.0f * clamped, (float) (sampleRate * 0.45));
            const float gSkirt = (float) std::tan (orbitmath::pi * (double) skirtHz / sampleRate);
            skirt = gSkirt / (1.0f + gSkirt);
        }

        struct LowHigh
        {
            float low = 0.0f;
            float high = 0.0f;
        };

        LowHigh processSample (float input) noexcept
        {
            const float v3 = input - state2;
            const float v1 = a1 * state1 + a2 * v3;
            const float v2 = state2 + a2 * state1 + a3 * v3;
            state1 = 2.0f * v1 - state1;
            state2 = 2.0f * v2 - state2;

            const float broadLow = damping * v1 + v2;
            const float v = (broadLow - skirtState) * skirt;
            const float low = v + skirtState;
            skirtState = low + v;

            return { low, input - low };
        }

    private:
        static constexpr float damping = 1.41421356f; // 1/Q, Butterworth

        double sampleRate = 44100.0;
        float crossoverHz = -1.0f;
        float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f;
        float skirt = 1.0f;
        float state1 = 0.0f, state2 = 0.0f, skirtState = 0.0f;
    };
}
