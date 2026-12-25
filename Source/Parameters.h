#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/DnaGeometry.h"
#include "dsp/HeadModel.h"

/**
 * Central definition of every DNA Orbit parameter: IDs (never renamed once
 * shipped), ranges, defaults, and the APVTS layout factory. Also holds the
 * Sync Division -> beats-per-cycle mapping used for tempo sync.
 */
namespace dnaorbit::params
{
    // --- How the listener moves through the DNA
    inline constexpr const char* rateID       = "rate";
    inline constexpr const char* syncID       = "sync";
    inline constexpr const char* divisionID   = "division";
    inline constexpr const char* phaseModeID  = "phaseMode";
    inline constexpr const char* startPhaseID = "startPhase";
    inline constexpr const char* directionID  = "direction";

    // --- How large it is, and how long sound stays on it
    inline constexpr const char* sizeID  = "dnaSize";
    inline constexpr const char* trailID = "trail";

    // --- Its shape
    inline constexpr const char* strandAngleID  = "strandAngle";
    inline constexpr const char* pairsPerTurnID = "pairsPerTurn";
    inline constexpr const char* riseID         = "rise";
    inline constexpr const char* handednessID   = "handedness";

    // --- The sound's way along the strands
    inline constexpr const char* strandSpeedID   = "strandSpeed";
    inline constexpr const char* entryID         = "entry";
    inline constexpr const char* readDirectionID = "readDirection";

    // --- The listener
    inline constexpr const char* orientationID = "orientation";
    inline constexpr const char* headAmountID  = "headAmount";
    inline constexpr const char* headSizeID    = "headSize";

    // --- Output
    inline constexpr const char* outputID      = "output";
    inline constexpr const char* autoGainID    = "autoGain";
    inline constexpr const char* softBypassID  = "softBypass";
    inline constexpr const char* monoPreviewID = "monoPreview";

    /**
     * What is known about real B-DNA (sources: ADR-021). These are the only
     * parameters with a right answer; "back to the real values" resets them.
     */
    inline constexpr const char* measuredIDs[] = { strandAngleID, pairsPerTurnID, riseID, handednessID, strandSpeedID };

    /**
     * State schema version, stored as a property on apvts.state.
     *
     *   1-3 - two sound images turning around the listener (radius, depth,
     *         mix, ...). That engine is gone (ADR-022): projects open, keep the
     *         parameters that still exist, and sound different.
     *   4   - the sound is computed from the geometry of DNA (ADR-021).
     *
     * Bump this only when a *missing* property has to be interpreted
     * differently; APVTS gives ordinary new parameters their defaults.
     */
    inline constexpr const char* schemaVersionPropertyID = "dnaOrbitSchemaVersion";
    inline constexpr int currentStateSchemaVersion = 4;

    /** A save without the property predates it, and is schema 1 by definition. */
    inline constexpr int legacyUnversionedSchema = 1;

    /**
     * Editor-only state (whether the fine adjustments are unfolded, window size) lives in its own
     * child node under apvts.state rather than as flat root properties, so it
     * stays clearly separate from anything that affects the sound. Every
     * project saved before this existed has these three as flat root
     * properties instead - see PluginProcessor::setStateInformation for the
     * one-time migration that moves them into this node.
     */
    inline constexpr const char* uiStateNodeID        = "uiState";
    /** 1 = the fine adjustments are unfolded. (Once the number of a tab, hence the name.) */
    inline constexpr const char* editorPagePropertyID   = "editorPage";
    inline constexpr const char* editorWidthPropertyID  = "editorWidth";
    inline constexpr const char* editorHeightPropertyID = "editorHeight";
    /** Name of the factory preset last picked; empty/absent = none. */
    inline constexpr const char* presetNamePropertyID   = "presetName";

    inline constexpr float rateMinHz = 0.02f;
    inline constexpr float rateMaxHz = 4.0f;
    inline constexpr float rateDefaultHz = 1.0f / 3.0f;

    inline const juce::StringArray syncDivisionChoices {
        "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8"
    };

    /**
     * How many bars each division choice spans, independent of time
     * signature (a "bar" always means one measure, whatever its length).
     */
    inline double divisionIndexToBars (int index) noexcept
    {
        switch (index)
        {
            case 0: return 4.0;   // 4 bars
            case 1: return 2.0;   // 2 bars
            case 2: return 1.0;   // 1 bar
            case 3: return 0.5;   // 1/2 bar
            case 4: return 0.25;  // 1/4 bar
            case 5: return 0.125; // 1/8 bar
            default: return 1.0;
        }
    }

    /**
     * Number of quarter-note beats per one full helical turn. quarterNotesPerBar
     * defaults to 4/4 for any caller that does not have host time-signature
     * info; passing the host's actual numerator*4/denominator makes "N bars"
     * mean the same wall-clock duration under any time signature (see
     * docs/commercial-upgrade/02_DSP再設計仕様書.md §5.4).
     */
    inline double divisionIndexToBeats (int index, double quarterNotesPerBar = 4.0) noexcept
    {
        if (quarterNotesPerBar <= 0.0)
            quarterNotesPerBar = 4.0;
        return divisionIndexToBars (index) * quarterNotesPerBar;
    }

    /** Converts a host tempo (BPM) and division index into turns per second in Hz. */
    inline double syncedRateHz (double bpm, int divisionIndex, double quarterNotesPerBar = 4.0) noexcept
    {
        const double beatsPerCycle = divisionIndexToBeats (divisionIndex, quarterNotesPerBar);
        if (bpm <= 0.0 || beatsPerCycle <= 0.0)
            return rateDefaultHz;
        const double secondsPerCycle = beatsPerCycle * (60.0 / bpm);
        if (secondsPerCycle <= 0.0)
            return rateDefaultHz;
        // Not the Rate knob's range: clamping to its 4 Hz would quietly drop out
        // of sync at 1/8 bar above 120 BPM. This only guards against nonsense.
        return juce::jlimit (0.001, 20.0, 1.0 / secondsPerCycle);
    }

    /** "80" rather than "80.00"; one decimal only where there is one to show. */
    inline juce::String formatNumber (float value, int maxDecimals = 1)
    {
        const float scale = std::pow (10.0f, (float) maxDecimals);
        const float rounded = std::round (value * scale) / scale;
        return juce::approximatelyEqual (rounded, std::round (rounded))
             ? juce::String (juce::roundToInt (rounded))
             : juce::String (rounded, maxDecimals);
    }

    inline juce::AudioParameterFloatAttributes numberAttributes (const juce::String& label, int maxDecimals = 1)
    {
        return juce::AudioParameterFloatAttributes()
            .withLabel (label)
            .withStringFromValueFunction ([maxDecimals] (float value, int) { return formatNumber (value, maxDecimals); })
            .withValueFromStringFunction ([] (const juce::String& text) { return text.getFloatValue(); });
    }

    inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> paramList;

        // Rate is displayed as seconds-per-revolution rather than Hz: "3 s per
        // turn" is far more intuitive than "0.33 Hz".
        // The ID, range and skew are unchanged - only the display text differs.
        paramList.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { rateID, 1 }, "Rate",
            juce::NormalisableRange<float> (rateMinHz, rateMaxHz, 0.0001f, 0.35f), rateDefaultHz,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float hz, int)
                {
                    if (hz <= 0.0f)
                        return juce::String ("-");
                    const float secondsPerTurn = 1.0f / hz;
                    // juce::String(const char*) parses as ASCII, so wrap UTF-8 explicitly.
                    return juce::String (secondsPerTurn, secondsPerTurn < 10.0f ? 2 : 1)
                         + juce::String (juce::CharPointer_UTF8 ("秒/周"));
                })
                .withValueFromStringFunction ([] (const juce::String& text)
                {
                    // Seconds per turn, matching the display - or Hz if typed as such.
                    const float number = text.getFloatValue();
                    if (number <= 0.0f)
                        return rateDefaultHz;
                    return juce::jlimit (rateMinHz, rateMaxHz,
                                         text.containsIgnoreCase ("hz") ? number : 1.0f / number);
                })));

        paramList.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { syncID, 1 }, "Sync", false));

        paramList.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { divisionID, 1 }, "Sync Division", syncDivisionChoices, 2));

        const auto addNumber = [&paramList] (const char* id, const char* name, const juce::NormalisableRange<float>& range,
                                             float defaultValue, const juce::String& label, int decimals)
        {
            paramList.push_back (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { id, 1 }, name, range, range.snapToLegalValue (defaultValue), numberAttributes (label, decimals)));
        };
        const auto addChoice = [&paramList] (const char* id, const char* name, const juce::StringArray& choices)
        {
            paramList.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, choices, 0));
        };
        const auto utf8 = [] (const char* text) { return juce::String (juce::CharPointer_UTF8 (text)); };
        const auto centredOn = [] (float low, float high, float interval, float centre)
        {
            juce::NormalisableRange<float> range { low, high, interval };
            range.setSkewForCentre (centre);
            return range;
        };

        // Free runs on its own; Retrigger returns to Start Phase whenever
        // playback starts; Host Lock follows the song position. See ADR-007.
        addChoice (phaseModeID, "Phase Mode", { "Free", "Retrigger", "Host Lock" });
        addNumber (startPhaseID, "Start Phase", { 0.0f, 360.0f, 0.01f }, 0.0f, utf8 ("°"), 1);
        addChoice (directionID, "Direction", { "Up", "Down" });

        addNumber (sizeID, "DNA Size", centredOn (0.3f, 4.0f, 0.01f, 1.0f), 1.0f, "m", 2);
        addNumber (trailID, "Trail", centredOn (0.25f, 6.0f, 0.01f, 1.2f), 1.0f, utf8 ("巻き"), 2);

        // Shape: the defaults are the real thing. See measuredIDs.
        addNumber (strandAngleID, "Strand Angle", { 90.0f, 180.0f, 0.1f }, (float) dna::strandAngleDegrees, utf8 ("°"), 1);
        addNumber (pairsPerTurnID, "Base Pairs per Turn", { 7.0f, 14.0f, 0.01f }, (float) dna::basePairsPerTurn, "bp", 2);
        addNumber (riseID, "Base Pair Rise", { 2.0f, 5.0f, 0.01f }, (float) dna::risePerBasePair, utf8 ("Å"), 2);
        addChoice (handednessID, "Handedness", { "Right", "Left" });

        addNumber (strandSpeedID, "Strand Speed", centredOn (0.5f, 3.0f, 0.001f, 1.27f), (float) dna::strandSpeedRatio, utf8 ("倍"), 2);
        addNumber (entryID, "Entry", { 0.0f, 3.0f, 0.01f }, 0.0f, utf8 ("巻き"), 2);
        addChoice (readDirectionID, "Read Direction", { "3'-5'", "5'-3'" });

        addChoice (orientationID, "Orientation", { "Upright", "Tunnel" });
        addNumber (headAmountID, "Head Colour", { 0.0f, 100.0f, 0.01f }, 100.0f, "%", 1);
        addNumber (headSizeID, "Head Size", { 13.0f, 22.0f, 0.01f }, (float) (200.0 * dsp::HeadModel::averageRadius), "cm", 1);

        addNumber (outputID, "Output", { -12.0f, 6.0f, 0.01f }, 0.0f, "dB", 1);

        // Keeps the output as loud as the input whatever the geometry is.
        paramList.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { autoGainID, 1 }, "Auto Gain", true));

        // Also the host's own bypass (ADR-018); crossfades, nothing freezes.
        paramList.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { softBypassID, 1 }, "Soft Bypass", false));

        // Monitoring only: never part of an offline bounce (ADR-009).
        paramList.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { monoPreviewID, 1 }, "Mono Preview", false));

        return { paramList.begin(), paramList.end() };
    }
}
