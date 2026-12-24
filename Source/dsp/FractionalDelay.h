#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace dnaorbit::dsp
{
    namespace detail
    {
        /** Reciprocal denominators of the Lagrange basis on nodes 0..N-1. */
        template <std::size_t N>
        constexpr std::array<float, N> makeLagrangeWeights()
        {
            std::array<float, N> weights {};
            for (std::size_t k = 0; k < N; ++k)
            {
                double denominator = 1.0;
                for (std::size_t j = 0; j < N; ++j)
                    if (j != k)
                        denominator *= (double) k - (double) j;
                weights[k] = (float) (1.0 / denominator);
            }
            return weights;
        }
    }

    /**
     * Single-channel fractional delay line with 7th-order (8-point) Lagrange
     * interpolation.
     *
     * The strands' delays are always moving, so the interpolator's treble
     * response is swept through its fractional positions continuously. With
     * the 3rd-order interpolator used previously, half-sample positions are
     * several dB darker than whole-sample ones near the top of the band, which
     * amplitude-modulates treble at the rate the delay crosses whole samples -
     * audible as fine grit on bright material. Eight points push that error
     * well above the range that matters.
     *
     * Centred interpolation needs samples on both sides of the read point, so
     * very short delays step down to a lower order. Every order is exact at
     * whole-sample delays, and the order only ever changes at a whole sample,
     * so the output is continuous across the switch - and a delay of exactly 0
     * returns the newest sample untouched, with no added latency.
     */
    class FractionalDelay
    {
    public:
        /** Allocates; never call on the audio thread. */
        void prepare (int maximumDelaySamples)
        {
            std::size_t size = 32;
            while (size < (std::size_t) std::max (1, maximumDelaySamples) + 16)
                size *= 2;

            buffer.assign (size, 0.0f);
            mask = size - 1;
            newest = 0;
            maximumDelay = (float) std::max (1, maximumDelaySamples);
        }

        void reset() noexcept
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            newest = 0;
        }

        void push (float sample) noexcept
        {
            newest = (newest + 1) & mask;
            buffer[newest] = sample;
        }

        /** Reads `delaySamples` behind the most recently pushed sample. */
        float read (float delaySamples) const noexcept
        {
            const float delay = std::clamp (delaySamples, 0.0f, maximumDelay);
            const int whole = (int) delay;

            if (whole < 2)
                return interpolate (lagrange3, 0, delay);
            if (whole < 3)
                return interpolate (lagrange5, 0, delay);

            const int firstTap = whole - 3;
            return interpolate (lagrange7, firstTap, delay - (float) firstTap);
        }

        float getMaximumDelay() const noexcept { return maximumDelay; }

    private:
        template <std::size_t N>
        float interpolate (const std::array<float, N>& weights, int firstTap, float position) const noexcept
        {
            // products[k] = PROD over j < k of (position - j); the running
            // suffix supplies the j > k half, so the basis costs O(N).
            std::array<float, N> products;
            float running = 1.0f;
            for (std::size_t k = 0; k < N; ++k)
            {
                products[k] = running;
                running *= position - (float) k;
            }

            float suffix = 1.0f, sum = 0.0f;
            for (std::size_t k = N; k-- > 0;)
            {
                sum += weights[k] * products[k] * suffix
                     * buffer[(newest - (std::size_t) firstTap - k) & mask];
                suffix *= position - (float) k;
            }
            return sum;
        }

        static constexpr std::array<float, 4> lagrange3 = detail::makeLagrangeWeights<4>();
        static constexpr std::array<float, 6> lagrange5 = detail::makeLagrangeWeights<6>();
        static constexpr std::array<float, 8> lagrange7 = detail::makeLagrangeWeights<8>();

        std::vector<float> buffer = std::vector<float> (32, 0.0f);
        std::size_t mask = 31;
        std::size_t newest = 0;
        float maximumDelay = 16.0f;
    };
}
