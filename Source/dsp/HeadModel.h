#pragma once

#include <array>
#include <vector>

namespace dnaorbit::dsp
{
    /**
     * What a head does to sound from a given direction, measured on the KEMAR
     * dummy head (B. Gardner and K. Martin, MIT Media Lab, 1994).
     *
     * The measurement holds the colour only: minimum-phase filters, stored as
     * a few basis filters and one weight each per direction (see
     * Tools/prepare_kemar.py). Arrival times come from the geometry instead,
     * so they stay exact for sources that are near and moving.
     */
    class HeadModel
    {
    public:
        static constexpr int numBasis = 16;
        static constexpr double averageRadius = 0.0875; ///< of a head, in metres
        static constexpr double speedOfSound = 343.0;   ///< metres per second

        /** Loads the data and builds the basis filters. Allocates. */
        void prepare (double sampleRate);

        /** Basis filters, numTaps() each, one after another. */
        const float* basisFilter (int index) const noexcept { return filters.data() + (std::size_t) index * (std::size_t) taps; }
        int numTaps() const noexcept { return taps; }
        /** Samples by which every basis filter is late, to leave room for its own interpolation. */
        int filterDelay() const noexcept { return preDelay; }

        /**
         * Weights of the basis filters for one ear. Azimuth in radians from the
         * front towards that ear's own side, elevation in radians. Below -40
         * degrees there are no measurements; the lowest ring is used.
         */
        void weights (double azimuth, double elevation, float* destination) const noexcept;

        /** Length of the shortest path to an ear, around the head if need be. ear: 0 left, 1 right. */
        static double pathToEar (double x, double distance, int ear, double headRadius) noexcept;

    private:
        int taps = 0, preDelay = 0, numAzimuths = 0, numElevations = 0, lowestElevation = 0, elevationStep = 1;
        std::vector<float> filters, table;
    };
}
