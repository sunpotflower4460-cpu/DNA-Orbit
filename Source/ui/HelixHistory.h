#pragma once

#include <array>
#include <cmath>
#include "../dsp/OrbitMath.h"

namespace dnaorbit::ui
{
    /**
     * Ring buffer holding the recent time-history of the two strands' orbit
     * angles, resampled onto a fixed angular grid.
     *
     * The double helix drawn from this is not decoration: it IS the time-history
     * of the two strands' (x, z) positions. Two antipodal points rotating over
     * time trace a double helix as a matter of geometry, so the DNA shape falls
     * out of the actual physics.
     *
     * Two deliberate design choices:
     *
     *  - Entries are appended on a fixed ANGULAR step, so the helix has the same
     *    shape at every Rate from 0.02 Hz to 4 Hz.
     *  - We store the RELATIVE phase phi = thetaB - thetaA rather than thetaB.
     *    This makes the antipodal invariant structural: whenever phi == pi the
     *    midpoint of the two strands is exactly zero at every stored sample, so
     *    the centre line is provably straight rather than incidentally straight.
     *
     *  - The grid counts angle TRAVELLED, whichever way the orbit turns, so a
     *    counter-clockwise orbit draws its own (mirrored) helix.
     *
     * Nothing here is in screen coordinates - projection happens once per frame
     * elsewhere - so resizing the window never disturbs the stored history.
     */
    class HelixHistory
    {
    public:
        static constexpr int    size         = 140;
        static constexpr double visibleTurns = 1.75;
        static constexpr double angleStep    = visibleTurns * orbitmath::twoPi / (double) size;

        /** Live state polled from the engine. phaseA is UNWRAPPED total phase. */
        struct Live
        {
            double phaseA = 0.0;
            double phi = orbitmath::pi;
            double radius01 = 0.8;
        };

        struct Sample
        {
            double travel = 0.0; ///< total |angle| turned when this was recorded
            double phaseA = 0.0;
            double phi = orbitmath::pi;
            double radius01 = 0.8;
        };

        /** Fills the whole buffer by extrapolating backwards from the current state. */
        void reset (const Live& now) noexcept
        {
            liveTravel = 0.0;
            newestTravel = 0.0;
            sequence = 0;

            for (int i = 0; i < size; ++i)
            {
                // i == size-1 is the newest.
                const double behind = (double) (size - 1 - i) * angleStep;
                ring[(size_t) i] = { -behind, now.phaseA - direction * behind, now.phi, now.radius01 };
            }

            writeIndex = 0;              // next slot to overwrite is the oldest
            live = now;
            primed = true;
        }

        /**
         * Appends however many grid entries the phase advance calls for, interpolating
         * between the previous and current live state. Angular velocity is constant
         * between polls, so linear interpolation is exact in the steady state.
         */
        void advance (const Live& now) noexcept
        {
            if (! primed || ! std::isfinite (now.phaseA) || ! std::isfinite (now.phi))
            {
                reset (now);
                return;
            }

            const double previousPhase = live.phaseA;
            const double dPhase = now.phaseA - previousPhase;
            const double distance = std::abs (dPhase);

            // So far away that catching up is pointless (a long message-thread
            // stall, or the engine was reset): resynthesise instead of looping.
            if (distance > (double) size * angleStep)
            {
                reset (now);
                return;
            }

            if (distance > 0.0)
                direction = dPhase > 0.0 ? 1.0 : -1.0;

            // Unwrap phi relative to the previous value. phi moves by at most
            // maxRateDifference * dPhase per poll, so this is never ambiguous.
            const double targetPhi = previousPhi() + orbitmath::shortestAngleDelta (previousPhi(), now.phi);
            const double targetTravel = liveTravel + distance;

            int guard = 0;
            while (targetTravel - newestTravel >= angleStep && guard++ < size)
            {
                const double gridTravel = newestTravel + angleStep;
                const double t = distance > 1.0e-12
                               ? std::clamp ((gridTravel - liveTravel) / distance, 0.0, 1.0)
                               : 1.0;

                ring[(size_t) writeIndex] = { gridTravel,
                                              previousPhase + dPhase * t,
                                              previousPhi() + (targetPhi - previousPhi()) * t,
                                              live.radius01 + (now.radius01 - live.radius01) * t };

                writeIndex = (writeIndex + 1) % size;
                newestTravel = gridTravel;
                sequence = (sequence + 1) % sequenceModulus;
            }

            live = now;
            live.phi = targetPhi;
            liveTravel = targetTravel;
        }

        /** ageIndex 0 is the newest stored sample, size-1 the oldest. */
        const Sample& at (int ageIndex) const noexcept
        {
            const int index = ((writeIndex - 1 - ageIndex) % size + size) % size;
            return ring[(size_t) index];
        }

        /**
         * Continuous age of a stored sample in [0, 1], measured against the LIVE
         * phase rather than the grid. Without this the helix would advance one whole
         * slot at a time - at the default 0.12 Hz that is a visible ~3 px lurch every
         * 100 ms. Driving the vertical mapping from continuous phase makes it creep
         * smoothly at any Rate.
         */
        double ageOf (int ageIndex) const noexcept
        {
            const double span = visibleTurns * orbitmath::twoPi;
            return std::clamp ((liveTravel - at (ageIndex).travel) / span, 0.0, 1.0);
        }

        /**
         * Identifies a stored sample for as long as it exists, although its
         * ageIndex grows with every new entry. Anything drawn on only some of
         * the samples (nodes, rungs) must pick them by this, or it hops from
         * sample to sample instead of travelling with the helix.
         */
        int sequenceOf (int ageIndex) const noexcept
        {
            return (sequence - ageIndex + 2 * sequenceModulus) % sequenceModulus;
        }

        const Live& liveState() const noexcept { return live; }
        bool isPrimed() const noexcept { return primed; }

    private:
        double previousPhi() const noexcept { return live.phi; }

        std::array<Sample, (size_t) size> ring {};
        int writeIndex = 0;
        double newestTravel = 0.0;
        double liveTravel = 0.0;
        double direction = 1.0;
        /** Divisible by every stride the view uses. */
        static constexpr int sequenceModulus = 840;
        int sequence = 0;
        Live live {};
        bool primed = false;
    };
}
