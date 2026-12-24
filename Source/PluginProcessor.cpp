#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    /**
     * Every project saved before editor state got its own child node (see
     * params::uiStateNodeID) has editorPage/editorWidth/editorHeight as flat
     * properties directly on the root state. Move them into the child node so
     * an existing user's window size and tab selection still restore
     * correctly under the new layout, then drop the old root copies so
     * nothing reads two conflicting sources of truth going forward.
     */
    void migrateLegacyUiState (juce::ValueTree& root)
    {
        using namespace dnaorbit::params;

        auto uiState = root.getOrCreateChildWithName (uiStateNodeID, nullptr);

        for (const auto* legacyID : { editorPagePropertyID, editorWidthPropertyID, editorHeightPropertyID })
        {
            if (root.hasProperty (legacyID))
            {
                if (! uiState.hasProperty (legacyID))
                    uiState.setProperty (legacyID, root.getProperty (legacyID), nullptr);

                root.removeProperty (legacyID, nullptr);
            }
        }
    }
}

DNAOrbitAudioProcessor::DNAOrbitAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undoManager, "PARAMETERS", dnaorbit::params::createParameterLayout())
{
    rateHzParam   = apvts.getRawParameterValue (dnaorbit::params::rateID);
    syncParam     = apvts.getRawParameterValue (dnaorbit::params::syncID);
    divisionParam = apvts.getRawParameterValue (dnaorbit::params::divisionID);
    radiusParam   = apvts.getRawParameterValue (dnaorbit::params::radiusID);
    depthParam    = apvts.getRawParameterValue (dnaorbit::params::depthID);
    symmetryParam = apvts.getRawParameterValue (dnaorbit::params::symmetryID);
    twistParam    = apvts.getRawParameterValue (dnaorbit::params::twistID);
    coreParam     = apvts.getRawParameterValue (dnaorbit::params::coreID);
    nullCoreParam = apvts.getRawParameterValue (dnaorbit::params::nullCoreID);
    mixParam      = apvts.getRawParameterValue (dnaorbit::params::mixID);
    outputParam   = apvts.getRawParameterValue (dnaorbit::params::outputID);
    autoGainParam = apvts.getRawParameterValue (dnaorbit::params::autoGainID);
    stereoPreserveParam = apvts.getRawParameterValue (dnaorbit::params::stereoPreserveID);
    bassAnchorHzParam   = apvts.getRawParameterValue (dnaorbit::params::bassAnchorHzID);
    characterParam      = apvts.getRawParameterValue (dnaorbit::params::characterID);
    phaseModeParam      = apvts.getRawParameterValue (dnaorbit::params::phaseModeID);
    startPhaseParam     = apvts.getRawParameterValue (dnaorbit::params::startPhaseID);
    directionParam      = apvts.getRawParameterValue (dnaorbit::params::directionID);
    softBypassParam     = apvts.getRawParameterValue (dnaorbit::params::softBypassID);
    monoPreviewParam    = apvts.getRawParameterValue (dnaorbit::params::monoPreviewID);
}

void DNAOrbitAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    bypassScratchBuffer.setSize (2, samplesPerBlock, false, false, true);

    // Without this, every SmoothedValue starts this session at its default
    // current value of 0 and only reaches the host's actual settings by
    // ramping toward them once processBlock() calls setParameters() - so
    // Output, Mix, and everything else would audibly fade in from silence
    // over the first smoothing window after every prepareToPlay() (plugin
    // load, sample-rate or buffer-size change).
    engine.primeParameters (currentParameterSnapshot());
}

void DNAOrbitAudioProcessor::releaseResources()
{
    engine.reset();
}

void DNAOrbitAudioProcessor::reset()
{
    // Hosts call this to drop tails (e.g. on a transport stop or before a
    // bounce); without it the delay lines and crossover would leak the end of
    // the previous take into the start of the next one.
    engine.reset();
}

bool DNAOrbitAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto outSet = layouts.getMainOutputChannelSet();
    if (outSet != juce::AudioChannelSet::stereo())
        return false;

    const auto inSet = layouts.getMainInputChannelSet();
    if (inSet != juce::AudioChannelSet::mono() && inSet != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

DNAOrbitAudioProcessor::HostTransport DNAOrbitAudioProcessor::readHostTransport() const noexcept
{
    HostTransport host;

    if (auto* currentPlayHead = getPlayHead())
    {
        if (const auto position = currentPlayHead->getPosition())
        {
            host.isPlaying = position->getIsPlaying();

            if (const auto bpm = position->getBpm())
                if (std::isfinite (*bpm) && *bpm > 0.0)
                    host.bpm = *bpm;

            if (const auto ppq = position->getPpqPosition())
            {
                host.ppq = *ppq;
                host.hasPpq = std::isfinite (*ppq);
            }

            if (const auto timeSig = position->getTimeSignature())
                if (timeSig->numerator > 0 && timeSig->denominator > 0)
                    host.quarterNotesPerBar = (double) timeSig->numerator * 4.0 / (double) timeSig->denominator;
        }
    }

    return host;
}

dnaorbit::dsp::HelixEngine::Parameters DNAOrbitAudioProcessor::currentParameterSnapshot() const noexcept
{
    // (int) of a NaN float is undefined behaviour, so guard before casting
    // rather than relying on HelixEngine's own clamps, which can only run
    // after the cast has already happened.
    const auto choiceIndex = [] (const std::atomic<float>* parameter, int fallback)
    {
        const float raw = parameter->load();
        return std::isfinite (raw) ? (int) raw : fallback;
    };

    const auto host = readHostTransport();
    const int  division  = choiceIndex (divisionParam, 2);
    const bool syncOn    = syncParam->load() > 0.5f;
    const bool hasTempo  = host.bpm > 0.0;

    dnaorbit::dsp::HelixEngine::Parameters p;
    p.rateHz = syncOn && hasTempo
             ? (float) dnaorbit::params::syncedRateHz (host.bpm, division, host.quarterNotesPerBar)
             : rateHzParam->load();
    p.radius01   = radiusParam->load()   / 100.0f;
    p.depth01    = depthParam->load()    / 100.0f;
    p.symmetry01 = symmetryParam->load() / 100.0f;
    p.twistMs    = twistParam->load();
    p.core01     = coreParam->load()     / 100.0f;
    p.nullCore   = nullCoreParam->load() > 0.5f;
    p.mix01      = mixParam->load()      / 100.0f;
    p.outputDb   = outputParam->load();
    p.autoGain   = autoGainParam->load() > 0.5f;
    p.stereoPreserve01 = stereoPreserveParam->load() / 100.0f;
    p.bassAnchorHz     = bassAnchorHzParam->load();
    p.character      = choiceIndex (characterParam, 0);
    p.phaseMode      = choiceIndex (phaseModeParam, 0);
    p.startPhaseDeg  = startPhaseParam->load();
    p.clockwise      = directionParam->load() < 0.5f; // choice index 0 = CW

    p.hostIsPlaying      = host.isPlaying;
    p.hostHasPpq         = host.hasPpq;
    p.hostPpqPosition    = host.ppq;
    p.hostBeatsPerSecond = host.bpm / 60.0;
    p.hostCycleBeats     = dnaorbit::params::divisionIndexToBeats (division, host.quarterNotesPerBar);

    // Record what actually won, so the editor can say so rather than leaving
    // an inert Rate knob looking live (spec 03 §3.1). Relaxed ordering is
    // enough: display-only state with no happens-before relationship.
    const auto source = p.phaseMode == 2 && host.isPlaying && host.hasPpq ? RateSource::lockedToHost
                      : ! syncOn  ? RateSource::freeRunning
                      : hasTempo  ? RateSource::syncedToHost
                                  : RateSource::syncFallbackNoTempo;
    uiRateSource.store (static_cast<int> (source), std::memory_order_relaxed);
    uiEffectiveRateHz.store (source == RateSource::lockedToHost && hasTempo
                                 ? (float) (p.hostBeatsPerSecond / p.hostCycleBeats) : p.rateHz,
                             std::memory_order_relaxed);
    uiHostPlaying.store (host.isPlaying, std::memory_order_relaxed);

    p.softBypass = softBypassParam->load() > 0.5f;
    // A monitoring aid must never end up in the delivered file: a Mono Preview
    // left on by accident is ignored while the host renders offline.
    p.monoPreview = monoPreviewParam->load() > 0.5f && ! isNonRealtime();

    return p;
}

void DNAOrbitAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();

    for (int ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const auto p = currentParameterSnapshot();

    engine.setParameters (p);
    engine.process (buffer, totalNumInputChannels);
}

void DNAOrbitAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Only reached by hosts that bypass the plugin without going through
    // getBypassParameter(); everyone else gets the click-free crossfade.
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    // Keep the engine's internal state (orbit phase, smoothers, filter/delay
    // state, and the atomics the 3D visualiser reads) advancing while
    // bypassed, instead of freezing it. Without this, un-bypassing resumes
    // from a stale phase - a jump the host's own bypass toggle can make
    // audible - and the helix view appears to simply stop while bypassed.
    // This runs the real DSP on a scratch copy so the actual output stays an
    // exact dry passthrough; only bypassScratchBuffer is written here.
    //
    // bypassScratchBuffer is sized once in prepareToPlay() and never resized
    // on the audio thread. If a host ever hands us a block larger than it
    // negotiated (a contract violation, but hosts do have bugs), skip the
    // state advance rather than risk an audio-thread allocation - the dry
    // passthrough below is unaffected either way.
    if (numSamples <= bypassScratchBuffer.getNumSamples())
    {
        for (int ch = 0; ch < 2; ++ch)
            bypassScratchBuffer.copyFrom (ch, 0, buffer, juce::jmin (ch, totalNumInputChannels - 1), 0, numSamples);

        juce::AudioBuffer<float> scratchView (bypassScratchBuffer.getArrayOfWritePointers(), 2, numSamples);
        engine.setParameters (currentParameterSnapshot());
        engine.process (scratchView, totalNumInputChannels);
    }

    // For mono-in/stereo-out, duplicate the input so bypass still yields a
    // sensible stereo signal that matches the input. Stereo-in/stereo-out is
    // already an untouched pass-through.
    for (int ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch)
        buffer.copyFrom (ch, 0, buffer, 0, 0, numSamples);
}

juce::AudioProcessorEditor* DNAOrbitAudioProcessor::createEditor()
{
    return new DNAOrbitAudioProcessorEditor (*this);
}

void DNAOrbitAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty (dnaorbit::params::schemaVersionPropertyID,
                        dnaorbit::params::currentStateSchemaVersion, nullptr);
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void DNAOrbitAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));

    if (xmlState == nullptr)
        return;

    if (! xmlState->hasTagName (apvts.state.getType()))
        return;

    // A project saved before this property existed has no schemaVersion at
    // all - that is, by definition, schema 1 (today's format when the
    // property was introduced), not "whatever the current version is".
    // Read before replaceState: the source XML is the ground truth for what
    // was actually saved, not any value already sitting on the live
    // apvts.state.
    loadedSchemaVersion = xmlState->getIntAttribute (dnaorbit::params::schemaVersionPropertyID,
                                                      dnaorbit::params::legacyUnversionedSchema);

    apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
    migrateLegacyUiState (apvts.state);

    // Stereo Preserve did not exist before schema 2: a schema-1 save has no
    // stereoPreserve PARAM node at all, so APVTS already fell back to the
    // parameter's declared (current-product) default of 70% via
    // replaceState() above. Force it to 0% instead so a pre-existing project
    // reproduces its original sound exactly - see the schema-version doc
    // comment in Parameters.h and Tests/BaselineRegressionTests.cpp.
    if (loadedSchemaVersion < dnaorbit::params::stereoPreserveIntroducedInSchema)
    {
        if (auto* stereoPreserve = apvts.getParameter (dnaorbit::params::stereoPreserveID))
            stereoPreserve->setValueNotifyingHost (stereoPreserve->convertTo0to1 (dnaorbit::params::stereoPreserveLegacyPercent));
    }

    // Same reasoning for Bass Anchor: a save from before schema 3 has no
    // bassAnchorHz PARAM node, so it is force-set to 20Hz (the exact DSP
    // bypass value - see HelixEngine::process()) rather than the current
    // product default.
    if (loadedSchemaVersion < dnaorbit::params::bassAnchorIntroducedInSchema)
    {
        if (auto* bassAnchor = apvts.getParameter (dnaorbit::params::bassAnchorHzID))
            bassAnchor->setValueNotifyingHost (bassAnchor->convertTo0to1 (dnaorbit::params::bassAnchorLegacyHz));
    }

    // Loading is not an edit. copyState() flushes the legacy values above into
    // the tree now rather than on APVTS's timer, so that clearing really does
    // leave nothing behind - otherwise the first Ctrl+Z after opening an old
    // project would "undo" its compatibility settings.
    apvts.copyState();
    undoManager.clearUndoHistory();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DNAOrbitAudioProcessor();
}
