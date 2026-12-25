#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "DnaGeometry.h"
#include "HeadModel.h"

namespace dnaorbit::dsp
{
    /**
     * Sound carried by the two strands of a DNA molecule that the listener is
     * travelling through.
     *
     * The signal gets on at one place, runs along both strands in opposite
     * directions, and leaves them a little at every base pair. What arrives at
     * each ear is the sum over all those phosphates: delayed by the way along
     * the strand and through the air, weakened by distance, coloured by the
     * head, shifted in pitch by the motion. There is no dry signal, no panner
     * and no LFO: opening, closing and turning all follow from the geometry.
     *
     * Works on control intervals. Within one, delays, gains and weights move
     * linearly. A change of geometry crossfades between two complete renderings
     * rather than sweeping the delays, which would bend the pitch.
     */
    class HelixPropagation
    {
    public:
        struct Geometry
        {
            dna::Shape shape;
            double radius = 1.0;            ///< of the strands, in metres
            double trailTurns = 1.0;        ///< turns until the sound left on a strand is 60 dB down
            double speedRatio = dna::strandSpeedRatio; ///< sound along the strand over sound in air
            double entryTurns = 0.0;        ///< how far before the listener the sound gets on
            double head = 1.0;              ///< 0 = arrival times only, 1 = the measured head
            double headRadius = HeadModel::averageRadius; ///< metres; sets the arrival times
            bool   readingDirection = true; ///< runs 3'->5', as an enzyme reads; otherwise 5'->3'
            bool   tunnel = false;          ///< facing along the DNA; otherwise it stands upright

            /** Exact on purpose: any change at all is a new geometry. */
            bool operator== (const Geometry&) const = default; // NOLINT(clang-diagnostic-float-equal)
        };

        static constexpr int maxInterval = 256;

        void prepare (double sampleRate, int intervalSamples);
        void reset() noexcept;

        /** Takes effect at the next interval, through a crossfade unless snap is true. */
        void setGeometry (const Geometry& newGeometry, bool snap) noexcept;

        /** Moves the listener along the DNA, through a crossfade unless snap is true. */
        void jumpTo (double turns, bool snap) noexcept;

        /** True while a crossfade is running; geometry changes and jumps made meanwhile wait for it. */
        bool isCrossfading() const noexcept { return fadeRemaining > 0; }

        /**
         * Starts an interval that moves the listener by turnsStep. turnsPerSecond
         * is the speed the pitch shifts are based on. levelMatch 0..1.
         */
        void beginInterval (double turnsStep, double turnsPerSecond, float levelMatch) noexcept;

        /** Renders part of the current interval. in: what goes onto strand 0 and 1. */
        void render (const float* in0, const float* in1, float* left, float* right, int numSamples) noexcept;

        /** Where the listener is now, and is heading by the end of the interval. */
        double position() const noexcept { return sets[(std::size_t) active].turns; }

        /** Time until the last of the sound has died away, head and interpolation included. */
        static double tailSeconds (const Geometry&) noexcept;

        /** What a phosphate does to the sound on its way to one ear, before the head's colour. */
        struct Arrival
        {
            double seconds = 0.0;   ///< since the sound got on
            double gain = 0.0;      ///< 1 for a phosphate one strand radius away from the ear, at the entry
            double azimuth = 0.0, elevation = 0.0; ///< as for HeadModel::weights
        };
        /** At the left and the right ear. */
        static std::array<Arrival, 2> arrivals (const Geometry&, int strand, std::int64_t pair,
                                                double turns, double turnsPerSecond) noexcept;

        /** Gain that brings music carried by this geometry to the level it went in with. */
        float levelMatchingGain (const Geometry&) const noexcept;

    private:
        static constexpr int maxVoicesPerStrand = 84, maxTrailPairs = 64;
        static constexpr int numBuses = HeadModel::numBasis + 1; ///< the last one bypasses the head
        static constexpr int interpolationTaps = 12, interpolationPhases = 128;
        static constexpr double crossfadeSeconds = 0.04;
        static constexpr double maxDelaySeconds = 1.3;
        /** Motion beyond this is only reached by absurd tempos; pitch shifts stop growing there. */
        static constexpr double maxListenerSpeed = 100.0;

        /** One phosphate, as heard by one ear at one moment. */
        struct Ray
        {
            double delay = 0.0;
            float gain = 0.0f;
            std::array<float, (std::size_t) numBuses> weights {};
        };
        struct Voice
        {
            std::int64_t pair = INT64_MIN;
            std::array<Ray, 2> now, target;
        };
        struct VoiceSet
        {
            Geometry geometry;
            double turns = 0.0;
            double firstArrival = 0.0;  ///< seconds, taken off every delay
            float  matching = 1.0f;
            bool   primed = false;
            std::array<std::array<Voice, (std::size_t) maxVoicesPerStrand>, 2> voices;
            std::array<std::int64_t, 2> first {}, last {}; ///< pairs that sound in this interval
        };

        void applyGeometry (VoiceSet&, const Geometry&) noexcept;
        void updateVoices (VoiceSet&, double turnsStep, double turnsPerSecond) noexcept;
        void computeRays (const VoiceSet&, int strand, std::int64_t pair, double turns, double turnsPerSecond,
                          std::array<Ray, 2>&) const noexcept;
        static void pairRange (const Geometry&, int strand, double turns, double turnsPerSecond,
                               std::int64_t& first, std::int64_t& last) noexcept;
        void renderRay (const Ray& from, const Ray& to, float gainFrom, float gainTo,
                        int strand, int ear, int numSamples) noexcept;
        void applyHead (int ear, float* output, int numSamples) noexcept;

        static std::size_t slotOf (std::int64_t pair) noexcept
        {
            return (std::size_t) (((pair % maxVoicesPerStrand) + maxVoicesPerStrand) % maxVoicesPerStrand);
        }

        double sampleRate = 48000.0;
        int    interval = 32, positionInInterval = 0;

        HeadModel head;
        std::array<VoiceSet, 2> sets;
        int active = 0;

        /** Average over music's frequency range of cos(2 pi f t): how alike two copies t apart still are. */
        std::vector<float> alikeness;
        static constexpr double alikenessStep = 2.0e-5;

        Geometry wanted;
        float  levelMatchFrom = 1.0f, levelMatchTo = 1.0f;
        double jumpTarget = 0.0;
        bool   jumpPending = false;
        int    fadeRemaining = 0, fadeTotal = 1;

        std::array<std::vector<float>, 2> history; ///< written twice, so that reads never wrap
        std::size_t historySize = 0, writeIndex = 0;
        std::vector<float> interpolation;

        /** Per ear and bus: the last taps-1 samples followed by the ones being rendered. */
        std::vector<float> buses;
        int busStride = 0, busHistory = 0;
        float* bus (int ear, int index) noexcept { return buses.data() + (std::size_t) (ear * numBuses + index) * (std::size_t) busStride; }
        std::vector<float> scratch, rampedScratch;
    };
}
