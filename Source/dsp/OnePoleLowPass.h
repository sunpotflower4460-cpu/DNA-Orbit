#pragma once

#include <cmath>
#include <algorithm>
#include "OrbitMath.h"

namespace dnaorbit::dsp
{
    /**
     * Real-time-safe one-pole low-pass filter. The coefficient can
     * be changed every sample (smoothing happens upstream, see HelixEngine's
     * control-rate interpolation); this class only turns a cutoff frequency
     * into a stable coefficient and applies it, with denormal protection.
     */
    class OnePoleLowPass
    {
    public:
        void prepare (double newSampleRate) noexcept
        {
            sampleRate = newSampleRate;
            reset();
        }

        void reset() noexcept
        {
            state = 0.0f;
        }

        /**
         * Feedback coefficient for a cutoff. Separate from applying it so the
         * engine can compute it at control rate and interpolate per sample.
         */
        float coefficientFor (float cutoffHz) const noexcept
        {
            // std::clamp is UB if lo > hi, which would happen below ~41 Hz
            // sample rate - never a real audio rate, but the max() keeps this
            // safe regardless of what prepare() was called with.
            const float upperBound = std::max (20.0f, static_cast<float> (sampleRate * 0.49));
            const float clamped = std::clamp (cutoffHz, 20.0f, upperBound);
            return std::exp (-2.0f * static_cast<float> (orbitmath::pi) * clamped / static_cast<float> (sampleRate));
        }

        void setCoefficient (float newCoefficient) noexcept { coefficient = newCoefficient; }
        void setCutoffHz (float cutoffHz) noexcept          { coefficient = coefficientFor (cutoffHz); }

        float processSample (float input) noexcept
        {
            state = input + coefficient * (state - input);

            // Denormal protection.
            constexpr float antiDenormal = 1.0e-20f;
            state += antiDenormal;
            state -= antiDenormal;

            return state;
        }

    private:
        double sampleRate = 44100.0;
        float coefficient = 0.0f;
        float state = 0.0f;
    };
}
