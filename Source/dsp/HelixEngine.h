#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

#include "OrbitMath.h"
#include "OnePoleLowPass.h"
#include "StereoUtilities.h"
#include "CrossoverFilter.h"
#include "FractionalDelay.h"

namespace dnaorbit::dsp
{
    /**
     * Core DSP engine for DNA Orbit: two strands rotating around a shared
     * centre axis, combined with an optional Core signal and the
     * experimental NULL CORE (Wet mid-removal) mode.
     *
     * All parameter changes are smoothed; the audio thread never allocates,
     * locks, or touches the UI directly. Visual state is published through
     * std::atomic members that the editor polls on a timer.
     */
    class HelixEngine
    {
    public:
        HelixEngine() = default;

        struct Parameters
        {
            float rateHz     = 0.12f;
            float radius01   = 0.80f;
            float depth01    = 0.55f;
            float symmetry01 = 1.00f;
            float twistMs    = 5.0f;
            float core01     = 0.0f;
            bool  nullCore   = false;
            float mix01      = 0.35f;
            float outputDb   = 0.0f;
            bool  autoGain   = true;

            /**
             * 0 = Wet is built purely from Mid (the schema-1 behaviour:
             * anti-phase stereo input collapses Wet to silence, wide stereo
             * loses its L/R identity). At 0 < p <= 1, the two strands and
             * Core stay fed from Mid ONLY - so the orbit's energy is always
             * exactly balanced between Strand A and Strand B, regardless of
             * how asymmetric the input is between L and R - while the
             * input's Side content is added back as a separate, non-orbiting
             * "Stereo Preserve Bed" term at amount p (see process() and
             * docs/commercial-upgrade/decisions/ADR-004-stereo-preserve-bed.md).
             * This is a deliberate redesign from an earlier version that fed
             * L into Strand A and R into Strand B directly: that version
             * geometrically kept the two strands antipodal, but an
             * asymmetric input (e.g. L-only) made one strand's *energy*
             * dominate the other's, so the perceptual centre drifted toward
             * whichever strand carried more signal even though their
             * *positions* stayed exactly opposite. Feeding both strands from
             * Mid removes that failure mode entirely, by construction.
             *
             * Defaults to 0 here - the schema-1-compatible, source-
             * independent default - so any caller that forgets to set it
             * explicitly gets the old behaviour rather than a silent change;
             * the actual product default lives in Parameters.h and is
             * applied by PluginProcessor.
             */
            float stereoPreserve01 = 0.0f;

            /**
             * Crossover point in Hz (see BassSplitter) splitting input into a
             * low band (kept as a direct, non-orbiting, stereo-image-
             * preserving anchor) and a high band (which alone feeds the
             * strands/Core/Stereo-Preserve-bed). At the range minimum
             * (20Hz) the crossover is fully bypassed in the DSP - not just a
             * near-zero split - which is what makes 20Hz both the "Off"
             * display and the exact schema-2-and-earlier-compatible value.
             * Defaults to 20Hz (bypassed) here for the same reason
             * stereoPreserve01 defaults to 0 - the actual product default
             * lives in Parameters.h and is applied by PluginProcessor.
             */
            float bassAnchorHz = 20.0f;

            /**
             * 0 = Natural, 1 = Vivid, 2 = Deep. Scales the back-position
             * attenuation/cutoff/delay together (see applyParameters()).
             * Natural (the default here and the product default) reproduces
             * the fixed constants this engine always used before Character
             * existed exactly, so introducing this parameter changes no
             * existing project's sound - see
             * docs/commercial-upgrade/decisions/ADR-006-character.md for why
             * this deliberately does not match the spec's own suggested
             * absolute numbers for "Natural".
             */
            int character = 0;

            /**
             * 0 = Free (this engine's original continuous, rate-integrated
             * phase - no PPQ dependency, no retrigger; the default, and the
             * only mode that existed before this parameter did, so it needed
             * no schema bump). 1 = Retrigger (resets to startPhaseDeg only
             * when hostIsPlaying transitions false -> true). 2 = Host Lock
             * (phase tracks the host's PPQ position directly; small errors
             * decay with a 30ms time constant, transport jumps - loops,
             * scrubs - crossfade to the new position over 30ms). See
             * beginBlockTransport() and ADR-007 / ADR-017.
             */
            int phaseMode = 0;

            /** Degrees; used by Retrigger and Host Lock only. */
            float startPhaseDeg = 0.0f;

            /**
             * True = clockwise (this engine's original, positive-increment
             * direction). Applies in every phase mode.
             */
            bool clockwise = true;

            /**
             * Beats per full orbit cycle for Host Lock, already resolved
             * from Sync Division and the host's time signature (quarter
             * notes per bar) by PluginProcessor - HelixEngine stays free of
             * APVTS/parameter-ID concerns, so it takes a plain beat count
             * rather than a division index.
             */
            double hostCycleBeats = 4.0;

            /** Host transport's current PPQ position (block start), for Host Lock. */
            double hostPpqPosition = 0.0;

            /**
             * False when the host is playing but reports no PPQ position: Host
             * Lock then free-runs instead of pinning the orbit to PPQ 0.
             */
            bool hostHasPpq = true;

            /**
             * Host tempo in quarter notes per second, so Host Lock can advance
             * its target WITHIN a block (an offline bounce may use very large
             * ones). 0 = unknown: rateHz is used instead.
             */
            double hostBeatsPerSecond = 0.0;

            /** Host transport play state, for Retrigger and Host Lock. */
            bool hostIsPlaying = false;

            /**
             * Soft Bypass, which is also the host's Bypass (ADR-018).
             * false (default) is this engine's normal processing - no
             * schema bump needed. When true, process() still runs the full
             * effect chain every block (nothing freezes) and crossfades the
             * final output to the dry input over ~30ms; see
             * softBypassSmoothed and ADR-008.
             */
            bool softBypass = false;

            /**
             * Monitoring-only: folds the finished output (applied after
             * Soft Bypass, so it previews whatever is actually being heard)
             * down to mono. false (default) leaves output untouched - no
             * schema bump needed. See monoPreviewSmoothed and ADR-009.
             */
            bool monoPreview = false;
        };

        void prepare (double newSampleRate, int maximumBlockSize, int maxChannelsHint);
        void reset();

        /** Call once per block before process(). Ramps smoothly toward newParams. */
        void setParameters (const Parameters& newParams) noexcept;

        /**
         * Call once, right after prepare(), with the current parameter snapshot.
         * Unlike setParameters(), this snaps every smoothed value immediately
         * instead of ramping - otherwise every parameter would audibly fade in
         * from its SmoothedValue default (0) over the first smoothing window
         * after every prepare() call.
         */
        void primeParameters (const Parameters& newParams) noexcept;

        /**
         * Processes buffer in place. `buffer` must contain exactly 2 channels;
         * the first `numInputChannels` channels hold valid input data (1 for
         * mono-in, 2 for stereo-in) and any remaining channels are assumed to
         * already be cleared by the caller.
         *
         * If called before prepare() (a host contract violation, but hosts do
         * have bugs), or with fewer than 2 channels, this is a safe no-op.
         *
         * The output does not depend on how the host slices time into blocks:
         * all control-rate work runs on its own fixed grid (controlInterval),
         * which carries over from one block to the next.
         */
        void process (juce::AudioBuffer<float>& buffer, int numInputChannels) noexcept;

        struct VisualState
        {
            /**
             * Unwrapped total orbit phase of strand A, wrapped only at a large
             * multiple of 2*pi. The UI reconstructs its history from this: a wrapped
             * angle would be ambiguous to unwrap after a message-thread stall (at
             * 4 Hz a 125 ms stall already exceeds pi), which would make the helix
             * jump or briefly run backwards.
             */
            double phaseA = 0.0;
            /**
             * Relative phase thetaB - thetaA, wrapped to [0, 2*pi). Publishing the
             * relative phase rather than thetaB keeps the antipodal invariant exact:
             * phi == pi means the strand midpoint is zero, whatever else drifts.
             */
            float phi = 0.0f;

            float thetaA = 0.0f;
            float thetaB = 0.0f;
            float radius01 = 0.0f;
            float centroidX = 0.0f;
            float centroidZ = 0.0f;
            float centroidDistance = 0.0f;
            float symmetry01 = 1.0f;
            bool  nullCoreOn = false;

            /** Output RMS (0..1-ish), used to make the visuals react to the audio. */
            float outputRms = 0.0f;
            /** L/R correlation of the output (~100ms average): +1 = mono, 0 = uncorrelated, -1 = out of phase. */
            float correlation = 1.0f;
        };

        /** Highest output sample magnitude per channel since the last call. Single consumer: the editor's meter. */
        struct Peaks { float left = 0.0f, right = 0.0f; };
        Peaks takeOutputPeaks() noexcept
        {
            return { uiPeakL.exchange (0.0f, std::memory_order_relaxed),
                     uiPeakR.exchange (0.0f, std::memory_order_relaxed) };
        }

        VisualState getVisualState() const noexcept;

    private:
        void applyParameters (const Parameters& p, bool snapImmediately) noexcept;

        /**
         * Everything expensive (trig, exp, pow, the loudness model) is
         * evaluated once per controlInterval samples at the END of the
         * interval, and interpolated linearly per sample. At the maximum
         * 4 Hz orbit and 48 kHz one interval is 0.008 rad, so the
         * interpolation error is below 1e-5 - while the engine costs a
         * fraction of evaluating everything per sample. See ADR-017.
         */
        static constexpr int controlInterval = 16;

        enum Control
        {
            strandAToL, strandAToR, strandBToL, strandBToR, ///< pan x strand gain x wet makeup
            backGainA, backGainB, coefficientA, coefficientB, delaySamplesA, delaySamplesB,
            coreGain, bedGain, bassAmount, nullCoreControl,
            dryGain, wetGain, bypassAmount, monoAmount,
            numControls
        };
        using ControlFrame = std::array<float, (std::size_t) numControls>;

        /** Current values of the smoothed parameters that only computeControls() needs. */
        struct Geometry
        {
            float radius = 0.8f, depth = 0.55f, symmetry = 1.0f, core = 0.0f,
                  mix = 0.35f, output = 1.0f, nullCore = 0.0f, autoGain = 1.0f, preserve = 0.0f,
                  bypass = 0.0f, mono = 0.0f, bass = 0.0f,
                  backAttenDb = 4.0f, backCutoffHz = 5000.0f;
        };

        void readSmoothers (int samplesToAdvance) noexcept;
        ControlFrame computeControls() const noexcept;
        void updateMixLawEstimate() noexcept;
        void beginBlockTransport() noexcept;
        void beginControlInterval() noexcept;
        void jumpOrbitTo (double newThetaA, double newThetaB) noexcept;
        double hostThetaB() const noexcept;
        void beginGhostCrossfade() noexcept;
        void followDelaySettings() noexcept;
        void advanceStrandB (double orbitStep, double sharedStep) noexcept;
        void renderSpan (float* left, float* right, bool stereoIn, int numSamples) noexcept;
        void publishVisualState() noexcept;
        void publishMeters (const juce::AudioBuffer<float>& buffer) noexcept;

        Geometry     geometry;
        ControlFrame current {}, step {}, target {};
        int  samplesLeftInInterval = 0;
        bool controlsPrimed = false;    ///< false until the first interval after prepare()/reset()

        // The increments applied by the interval in progress, so the UI can be
        // given the orbit position "now" rather than at the interval's end.
        double intervalStepA = 0.0, intervalStepPhi = 0.0;

        /**
         * After a transport jump, or a large change of a delay setting, the
         * previous read positions/gains stay alive as a "ghost" and crossfade
         * out. Sweeping the delay across the jump instead would be heard as a
         * pitch chirp.
         */
        ControlFrame ghost {};
        int ghostRemaining = 0, ghostTotal = 1;
        /** The ghost that was still fading when a second jump arrived; it keeps fading underneath. */
        ControlFrame olderGhost {};
        int olderGhostRemaining = 0;
        static constexpr double jumpCrossfadeSeconds = 0.03;
        /** Host Lock errors above this (radians) are transport jumps, not drift. */
        static constexpr double jumpThreshold = 0.15;

        /**
         * The delays that Twist, Depth and Character ask for, and the ones in
         * use. Slow changes glide, at a rate that bends the pitch by at most
         * 1%; anything the glide cannot keep up with crossfades instead.
         */
        struct DelaySettings { float twistMs = 5.0f, backMs = 4.4f; };
        DelaySettings delaysWanted, delays;
        static constexpr float delayGlideMsPerSecond = 10.0f;
        static constexpr float delayJumpThresholdMs = 0.3f;

        double sampleRate = 44100.0;
        bool   isPrepared = false;

        // Orbit state (double precision to avoid long-run drift).
        double thetaA = 0.0;
        double thetaB = orbitmath::pi;

        /**
         * Unwrapped phase accumulator for the UI, wrapped at a large multiple of
         * 2*pi so it never loses precision (double epsilon at this magnitude is
         * ~4e-12 rad) and so the UI can unwrap it unambiguously.
         */
        double phaseAccumA = 0.0;
        static constexpr double phaseModulus = orbitmath::twoPi * 4096.0;
        bool   symmetryLocked = true;

        /** Host Phase Lock: Retrigger detects the false->true edge of this. */
        bool wasHostPlaying = false;
        static constexpr double hostLockTimeConstantSeconds = 0.03; // within the 20-50ms spec window

        // Meter state (audio thread only).
        double meterLL = 0.0, meterRR = 0.0, meterLR = 0.0;

        // Fixed-duration linear resync ramp used when Symmetry returns to 100%
        // (see process()). Bounded and deterministic, unlike an exponential
        // tail, so it reliably completes within resyncDurationSeconds.
        double resyncStartError = 0.0;
        int    resyncSamplesRemaining = 0;
        int    resyncSamplesTotal = 1;

        // Smoothed parameters.
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> radiusSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> depthSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> symmetrySmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> coreSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputGainSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> nullCoreMixSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> rateHzSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> autoGainAmountSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> stereoPreserveSmoothed;
        /** 0 = normal processing, 1 = fully crossfaded to dry. ~30ms ramp. */
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> softBypassSmoothed;
        /** 0 = normal stereo, 1 = fully folded to mono. ~30ms ramp. */
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> monoPreviewSmoothed;

        // Character and Bass Anchor.
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> backAttenSmoothed, backCutoffSmoothed;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bassAnchorHzSmoothed, bassAmountSmoothed;

        /**
         * Slow (~200ms) running estimate of Dry/Wet correlation, used by the
         * correlation-aware Mix Law (see computeControls()) to cancel the
         * loudness bump that an equal-power Dry/Wet blend produces when Dry
         * and Wet are substantially correlated (e.g. Core-heavy, low-Radius/
         * Depth settings where Wet resembles Dry). A single one-pole time
         * constant rather than the spec's separate attack/release: correlation
         * is a statistical estimate, not a transient envelope.
         */
        float corrDryPowState = 0.0f;
        float corrWetPowState = 0.0f;
        float corrCrossState = 0.0f;
        float corrCoefficient = 0.0f;           ///< per controlInterval
        double sumDry = 0.0, sumWet = 0.0, sumCross = 0.0;
        int    numAccumulated = 0;
        static constexpr double correlationTimeConstantSeconds = 0.2;
        static constexpr float  maxMixLawCorrectionDb = 3.0f; // +/-3dB, per spec

        // Bass Anchor: one splitter per input channel. Skipped entirely while
        // its amount is zero ("Off"), which keeps that path bit-exact.
        BassSplitter bassAnchorL, bassAnchorR;
        bool bassActive = false;

        // Host transport: read once per block in applyParameters().
        int    currentPhaseMode = 0;
        float  currentStartPhaseDeg = 0.0f;
        bool   currentClockwise = true;
        double currentHostCycleBeats = 4.0;
        double currentHostPpqPosition = 0.0;
        double currentHostBeatsPerSecond = 0.0;
        bool   currentHostHasPpq = true;
        bool   currentHostIsPlaying = false;

        // Host Lock: the PPQ-derived angle at the next sample to be rendered.
        bool   hostLockActive = false;
        double hostTheta = 0.0;
        double hostTurns = 0.0;         ///< the same position as signed, unwrapped turns of strand A
        double hostIncrement = 0.0;     ///< radians per sample
        double hostLockDecay = 0.0;     ///< error remaining after one controlInterval
        double hostDriftDecay = 0.0;    ///< the same for strand B's drift, see advanceStrandB()
        static constexpr double hostDriftTimeConstantSeconds = 0.5;

        // Per-strand processing chains.
        OnePoleLowPass lowPassA, lowPassB;
        FractionalDelay delayA, delayB;

        static constexpr float strandGain       = 0.5f;
        static constexpr float frontCutoffHz     = 19000.0f;
        static constexpr double maxRateDifference = 0.03;
        static constexpr double symmetryLockThreshold = 0.999;
        static constexpr double resyncDurationSeconds = 0.2; // within the 100-300ms spec window
        static constexpr float  maxWetMakeupGain = 4.0f;     // +12 dB ceiling

        // Published for the UI thread; written once per block.
        std::atomic<float> uiThetaA { 0.0f };
        std::atomic<float> uiThetaB { static_cast<float> (orbitmath::pi) };
        std::atomic<float> uiRadius { 0.8f };
        std::atomic<float> uiCentroidX { 0.0f };
        std::atomic<float> uiCentroidZ { 0.0f };
        std::atomic<float> uiCentroidDistance { 0.0f };
        std::atomic<float> uiSymmetry { 1.0f };
        std::atomic<bool>  uiNullCoreOn { false };
        std::atomic<float> uiOutputRms { 0.0f };
        std::atomic<float> uiCorrelation { 1.0f };
        std::atomic<float> uiPeakL { 0.0f }, uiPeakR { 0.0f };
        std::atomic<double> uiPhaseA { 0.0 };
        std::atomic<float> uiPhi { (float) orbitmath::pi };

        // std::atomic<double> is not guaranteed lock-free by the standard; on a
        // target without native 8-byte atomics it would silently fall back to a
        // lock, breaking the audio thread's no-locking guarantee. True on every
        // platform this plugin currently ships for (x86-64, ARM64); fails loudly
        // at compile time rather than silently at runtime if that ever changes.
        static_assert (std::atomic<double>::is_always_lock_free,
                       "uiPhaseA must be lock-free on every platform this plugin ships for");

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelixEngine)
    };
}
