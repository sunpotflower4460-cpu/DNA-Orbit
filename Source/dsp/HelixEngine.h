#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <vector>

#include "HelixPropagation.h"

namespace dnaorbit::dsp
{
    /**
     * The audio engine: moves the listener through the DNA (free, in tempo or
     * locked to the song position), lets HelixPropagation compute what arrives
     * at the ears, and takes care of output level, bypass and metering.
     *
     * The audio thread never allocates, locks, or touches the UI. The left
     * input travels on one strand and the right input on the other; a mono
     * input travels on both.
     */
    class HelixEngine
    {
    public:
        HelixEngine() = default;

        struct Parameters
        {
            float rateHz = 1.0f / 3.0f;     ///< helical turns per second
            bool  forwards = true;          ///< up the DNA, otherwise down

            HelixPropagation::Geometry geometry;

            float outputDb = 0.0f;
            bool  autoGain = true;          ///< output as loud as the input, whatever the geometry

            /**
             * 0 = Free. 1 = Retrigger: back to startPhaseDeg whenever playback
             * starts. 2 = Host Lock: the place in the DNA follows from the song
             * position, so every pass and every bounce is the same. See ADR-007
             * and ADR-017.
             */
            int   phaseMode = 0;
            float startPhaseDeg = 0.0f;

            double hostCycleBeats = 4.0;      ///< quarter notes per turn, for Host Lock
            double hostPpqPosition = 0.0;     ///< at the start of the block
            bool   hostHasPpq = true;         ///< false: Host Lock runs freely
            double hostBeatsPerSecond = 0.0;  ///< 0 = unknown: rateHz is used
            bool   hostIsPlaying = false;

            bool softBypass = false;          ///< crossfades to the input; nothing freezes (ADR-008)
            bool monoPreview = false;         ///< folds down whatever is being heard (ADR-009)
        };

        void prepare (double newSampleRate, int maximumBlockSize, int maxChannelsHint);
        void reset();

        /** Call once per block before process(). Changes arrive smoothly. */
        void setParameters (const Parameters& p) noexcept { applyParameters (p, false); }

        /** Like setParameters(), but in one step: call once after prepare(). */
        void primeParameters (const Parameters& p) noexcept { applyParameters (p, true); }

        /**
         * Processes a buffer of two channels in place; the first
         * numInputChannels of them hold input. Does nothing before prepare() or
         * with fewer channels.
         *
         * The output does not depend on how the host slices time into blocks.
         */
        void process (juce::AudioBuffer<float>& buffer, int numInputChannels) noexcept;

        struct VisualState
        {
            double turns = 0.0;       ///< how far up the DNA the listener is
            float  strandLevel[2] {}; ///< RMS of what goes onto each strand
            float  outputRms = 0.0f;
            float  correlation = 1.0f; ///< of the output, over about 100 ms: +1 mono, 0 unrelated, -1 out of phase
        };
        VisualState getVisualState() const noexcept;

        /** Highest output sample per channel since the last call. Single consumer: the editor's meter. */
        struct Peaks { float left = 0.0f, right = 0.0f; };
        Peaks takeOutputPeaks() noexcept
        {
            return { uiPeakL.exchange (0.0f, std::memory_order_relaxed),
                     uiPeakR.exchange (0.0f, std::memory_order_relaxed) };
        }

        /** Samples between two evaluations of the geometry, about 1.3 ms. */
        int controlInterval() const noexcept { return interval; }

    private:
        using Smoothed = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;

        void applyParameters (const Parameters&, bool snap) noexcept;
        void beginBlockTransport() noexcept;
        void beginControlInterval() noexcept;
        void jumpTo (double turns) noexcept;
        void renderSpan (float* left, float* right, bool stereoIn, int numSamples) noexcept;
        void publishMeters (const juce::AudioBuffer<float>& buffer) noexcept;

        double sampleRate = 44100.0;
        bool   isPrepared = false;
        int    interval = 64, samplesLeftInInterval = 0;

        HelixPropagation propagation;
        Parameters now;                       ///< sanitised, as of this block

        /** Host Lock errors above this many turns are transport jumps, not drift. */
        static constexpr double jumpThresholdTurns = 0.024;
        static constexpr double hostLockSeconds = 0.03;
        double hostLockDecay = 0.0, speedDecay = 0.0;
        double hostTurns = 0.0, hostStep = 0.0;
        double intervalStep = 0.0;            ///< turns covered by the interval in progress
        double speed = 0.0;                   ///< turns per second, smoothed: what the pitch shifts follow
        bool   wasHostPlaying = false, hostLockActive = false;

        /** Loudest recent output: with nothing audible, jumps need no crossfade. */
        float recentPeak = 0.0f, recentPeakDecay = 0.0f;

        Smoothed rateHz, output, levelMatch, bypass, mono;

        std::vector<float> dryLeft, dryRight, wetLeft, wetRight; ///< one interval each

        double meterLL = 0.0, meterRR = 0.0, meterLR = 0.0;
        double inputPower[2] {};
        std::atomic<double> uiTurns { 0.0 };
        std::atomic<float>  uiStrandLevel[2] {};
        std::atomic<float>  uiOutputRms { 0.0f }, uiCorrelation { 1.0f }, uiPeakL { 0.0f }, uiPeakR { 0.0f };

        // A lock hidden inside an atomic would break the audio thread's promise.
        static_assert (std::atomic<double>::is_always_lock_free);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelixEngine)
    };
}
