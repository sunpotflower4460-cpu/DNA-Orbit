#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "EditHistory.h"
#include "Parameters.h"
#include "dsp/HelixEngine.h"

class DNAOrbitAudioProcessor : public juce::AudioProcessor
{
public:
    DNAOrbitAudioProcessor();
    ~DNAOrbitAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    /**
     * The in-plugin Soft Bypass doubles as the host's own Bypass, so both
     * buttons are one state and both get the 30ms crossfade. See ADR-018.
     */
    juce::AudioProcessorParameter* getBypassParameter() const override
    {
        return apvts.getParameter (dnaorbit::params::softBypassID);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    /**
     * How long sound stays on the strands and in the air after the input
     * stops. Hosts use it to decide how much more to render when bouncing.
     */
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    /**
     * Held by anything that touches apvts.state directly. Hosts may save or
     * load state on another thread while the editor is reading it.
     */
    juce::CriticalSection stateLock;

    /** Undo/redo of the edits made in the editor. Declared after what it refers to. */
    dnaorbit::EditHistory edits { apvts };

    dnaorbit::dsp::HelixEngine& getEngine() noexcept { return engine; }

    /** Schema version of the state loaded last; the current one if none was. */
    int getLoadedSchemaVersion() const noexcept { return loadedSchemaVersion; }

    /**
     * What is actually driving the rate right now, for the editor to
     * display. The UI/UX spec (03_UIUX再設計仕様書 §3.1) requires that a
     * control which has stopped affecting the sound must not look like it
     * still does: with Sync on and a host tempo available, the Rate
     * parameter is ignored entirely in favour of BPM x Division, and
     * without this the Rate knob would just silently do nothing.
     *
     * Published from the audio thread once per block and polled by the
     * editor's timer, same as the engine's other UI atomics.
     */
    enum class RateSource
    {
        freeRunning,          ///< the Rate knob
        syncedToHost,         ///< host tempo x Division
        syncFallbackNoTempo,  ///< Sync is on, but the host reports no tempo: the Rate knob
        lockedToHost          ///< Host Lock is following the song position
    };
    RateSource getRateSourceForUi() const noexcept
    {
        return static_cast<RateSource> (uiRateSource.load (std::memory_order_relaxed));
    }

    /** Helical turns per second the listener is really moving at, whatever decides it. */
    float getEffectiveRateHzForUi() const noexcept { return uiEffectiveRateHz.load (std::memory_order_relaxed); }

    /** The geometry the parameters describe. For the editor and the tail length as well as for the engine. */
    dnaorbit::dsp::HelixPropagation::Geometry currentGeometry() const noexcept;

    /** Host transport play state, for the Host Lock status chip (spec §3.4). */
    bool isHostPlayingForUi() const noexcept { return uiHostPlaying.load (std::memory_order_relaxed); }

private:
    dnaorbit::dsp::HelixEngine engine;

    /**
     * Scratch space for processBlockBypassed(): sized once in prepareToPlay()
     * so the audio thread never allocates. Lets the engine's internal state
     * (position, smoothers, delay lines) keep advancing while bypassed without
     * touching the audible dry passthrough - see processBlockBypassed().
     */
    juce::AudioBuffer<float> bypassScratchBuffer;

    // Written on the audio thread, read by the editor's timer. int rather
    // than the enum itself so the atomic is unambiguously lock-free on
    // every platform. mutable because they are published from
    // currentParameterSnapshot(), which is const: these
    // are observational side effects, not part of the object's logical
    // state, so const-ness of that query is still the honest signature.
    mutable std::atomic<int>  uiRateSource { 0 };
    mutable std::atomic<bool> uiHostPlaying { false };
    mutable std::atomic<float> uiEffectiveRateHz { dnaorbit::params::rateDefaultHz };

    std::atomic<float>* rateHzParam     = nullptr;
    std::atomic<float>* syncParam       = nullptr;
    std::atomic<float>* divisionParam   = nullptr;
    std::atomic<float>* phaseModeParam  = nullptr;
    std::atomic<float>* startPhaseParam = nullptr;
    std::atomic<float>* directionParam  = nullptr;
    std::atomic<float>* sizeParam       = nullptr;
    std::atomic<float>* trailParam      = nullptr;
    std::atomic<float>* strandAngleParam   = nullptr;
    std::atomic<float>* pairsPerTurnParam  = nullptr;
    std::atomic<float>* riseParam          = nullptr;
    std::atomic<float>* handednessParam    = nullptr;
    std::atomic<float>* strandSpeedParam   = nullptr;
    std::atomic<float>* entryParam         = nullptr;
    std::atomic<float>* readDirectionParam = nullptr;
    std::atomic<float>* orientationParam   = nullptr;
    std::atomic<float>* headAmountParam    = nullptr;
    std::atomic<float>* headSizeParam      = nullptr;
    std::atomic<float>* outputParam      = nullptr;
    std::atomic<float>* autoGainParam    = nullptr;
    std::atomic<float>* softBypassParam  = nullptr;
    std::atomic<float>* monoPreviewParam = nullptr;

    int loadedSchemaVersion = dnaorbit::params::currentStateSchemaVersion;

    /** The parts of the host's playhead this plugin uses, with safe fallbacks. */
    struct HostTransport
    {
        double bpm = 0.0;                 ///< 0 = not reported
        double ppq = 0.0;
        double quarterNotesPerBar = 4.0;
        bool   hasPpq = false;
        bool   isPlaying = false;
    };
    HostTransport readHostTransport() const noexcept;
    dnaorbit::dsp::HelixEngine::Parameters currentParameterSnapshot() const noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DNAOrbitAudioProcessor)
};
