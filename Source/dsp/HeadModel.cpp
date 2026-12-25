#include "HeadModel.h"
#include "DnaGeometry.h"

#include <BinaryData.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dnaorbit::dsp
{
    void HeadModel::prepare (double sampleRate)
    {
        const char* data = BinaryData::kemar_bin;
        const auto read = [&data] (auto* destination, std::size_t count)
        {
            // Little-endian, like every platform this ships for.
            std::memcpy (destination, data, count * sizeof (*destination));
            data += count * sizeof (*destination);
        };

        std::array<std::int32_t, 6> header {};
        read (header.data(), header.size());
        const int storedTaps = header[1];
        numAzimuths = header[2];
        numElevations = header[3];
        lowestElevation = header[4];
        elevationStep = header[5];

        std::vector<float> stored ((std::size_t) (numBasis * storedTaps));
        read (stored.data(), stored.size());

        std::vector<std::int16_t> packed ((std::size_t) (numAzimuths * numElevations * numBasis));
        read (packed.data(), packed.size());
        table.resize (packed.size());
        std::transform (packed.begin(), packed.end(), table.begin(), [] (std::int16_t v) { return (float) v / 32767.0f; });

        // Resample from 48 kHz with a windowed sinc. The filters start with
        // their largest sample, so its interpolation needs room before it.
        constexpr double storedRate = 48000.0;
        constexpr int halfWidth = 16;
        const double ratio = sampleRate / storedRate;
        const double bandwidth = std::min (1.0, ratio);
        preDelay = (int) std::ceil (8.0 * std::max (1.0, ratio));
        taps = preDelay + (int) std::ceil (storedTaps * ratio);
        filters.assign ((std::size_t) numBasis * (std::size_t) taps, 0.0f);

        for (int n = 0; n < taps; ++n)
        {
            const double at = (n - preDelay) / ratio;
            const int first = std::max (0, (int) std::ceil (at - halfWidth)), last = std::min (storedTaps - 1, (int) std::floor (at + halfWidth));
            for (int k = first; k <= last; ++k)
            {
                const double t = at - k;
                const double phase = dna::pi * t * bandwidth;
                const double window = std::pow (std::cos (dna::pi * t / (2.0 * (halfWidth + 1))), 2);
                const double kernel = (std::abs (phase) < 1.0e-9 ? 1.0 : std::sin (phase) / phase) * window * bandwidth / ratio;
                for (int b = 0; b < numBasis; ++b)
                    filters[(std::size_t) b * (std::size_t) taps + (std::size_t) n] += (float) (kernel * stored[(std::size_t) b * (std::size_t) storedTaps + (std::size_t) k]);
            }
        }
    }

    void HeadModel::weights (double azimuth, double elevation, float* destination) const noexcept
    {
        double a = azimuth * numAzimuths / dna::twoPi;
        a -= numAzimuths * std::floor (a / numAzimuths);
        const double e = std::clamp ((elevation * 180.0 / dna::pi - lowestElevation) / elevationStep, 0.0, numElevations - 1.0);

        const int a0 = std::min ((int) a, numAzimuths - 1), a1 = (a0 + 1) % numAzimuths;
        const int e0 = std::min ((int) e, numElevations - 2);
        const float fa = (float) (a - a0), fe = (float) (e - e0);

        const auto at = [&] (int elevationIndex, int azimuthIndex)
        {
            return table.data() + (std::size_t) ((elevationIndex * numAzimuths + azimuthIndex) * numBasis);
        };
        const float* p00 = at (e0, a0);
        const float* p01 = at (e0, a1);
        const float* p10 = at (e0 + 1, a0);
        const float* p11 = at (e0 + 1, a1);
        const float w00 = (1.0f - fe) * (1.0f - fa), w01 = (1.0f - fe) * fa, w10 = fe * (1.0f - fa), w11 = fe * fa;

        for (int k = 0; k < numBasis; ++k)
            destination[k] = w00 * p00[k] + w01 * p01[k] + w10 * p10[k] + w11 * p11[k];
    }

    double HeadModel::pathToEar (double x, double distance, int ear, double headRadius) noexcept
    {
        const double d = std::max (distance, 1.2 * headRadius);
        const double towardsEar = std::clamp ((ear == 0 ? -x : x) / d, -1.0, 1.0);
        const double horizon = headRadius / d;

        if (towardsEar > horizon) // the ear is in plain view
            return std::sqrt (d * d + headRadius * headRadius - 2.0 * d * headRadius * towardsEar);

        // Straight to the edge of the head, then around it.
        return std::sqrt (d * d - headRadius * headRadius) + headRadius * (std::acos (towardsEar) - std::acos (horizon));
    }
}
