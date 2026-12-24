#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/HelixView3D.h"
#include "ui/DnaLookAndFeel.h"
#include "ui/ParamSlider.h"
#include "ui/ReadoutPanel.h"

class DNAOrbitAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    explicit DNAOrbitAudioProcessorEditor (DNAOrbitAudioProcessor&);
    ~DNAOrbitAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    static constexpr int minWidth = 780, minHeight = 540, maxWidth = 1600, maxHeight = 1100;
    static constexpr int defaultWidth = 940, defaultHeight = 660;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    /** A rotary control with a Japanese name and a short explanation beneath it. */
    struct Knob
    {
        dnaorbit::ui::ParamSlider slider;
        juce::Label nameLabel, hintLabel;
        juce::String hint;
    };

    /** A caption with a drop-down bound to a choice parameter. */
    struct Choice
    {
        juce::Label label;
        juce::ComboBox box;
        std::unique_ptr<ComboAttachment> attachment;
    };

    /** A button drawn as a line icon. */
    struct IconButton : juce::Button
    {
        IconButton (const juce::String& name, juce::Path iconToUse) : juce::Button (name), icon (std::move (iconToUse)) {}
        void paintButton (juce::Graphics&, bool isHighlighted, bool isDown) override;
        juce::Path icon; ///< in a 16 x 16 box
    };

    /** Shows A and B with the audible one lit. */
    struct AbButton : juce::Button
    {
        AbButton() : juce::Button ("A/B") {}
        void paintButton (juce::Graphics&, bool isHighlighted, bool isDown) override;
        int activeSlot = 0;
    };

    void setUpKnob (Knob&, const char* paramID, const juce::String& name,
                    const juce::String& hint, const juce::String& tooltip);
    void setUpChoice (Choice&, const char* paramID, const juce::String& name,
                      const juce::StringArray& items, const juce::String& tooltip);
    void setUpToggle (juce::ToggleButton&, std::unique_ptr<ButtonAttachment>&, const char* paramID,
                      const juce::String& name, const juce::String& tooltip);
    void setUpHeader();
    void setUpBasicPage();
    void setUpDetailPage();

    void layOutHeader (juce::Rectangle<int>);
    void layOutKnobs (juce::Rectangle<int> row, std::initializer_list<Knob*>);
    void layOutDetailPage (juce::Rectangle<int>);

    void showPage (int page);
    void applyPreset (int presetIndex);
    void stepPreset (int direction);
    void undo();
    void redo();

    void timerCallback() override;
    void refreshHeader();
    void refreshTransport();
    void refreshInertControls();

    /**
     * A control that currently has no effect on the sound must not look as if
     * it did (spec 03 §3.1): it is dimmed and its hint says why. It stays
     * operable, so it can be set up in advance.
     */
    static void setInert (Knob&, bool isInert, const juce::String& reason);
    static void setInert (Choice&, bool isInert);

    float parameterValue (const char* paramID) const;

    /** Child ValueTree holding editor-only state (tab, window size); see Parameters.h. */
    juce::ValueTree uiStateTree() const;

    DNAOrbitAudioProcessor& processorRef;

    dnaorbit::ui::DnaLookAndFeel lookAndFeel;
    dnaorbit::ui::HelixView3D helixView;
    dnaorbit::ui::ReadoutPanel readouts;
    juce::TooltipWindow tooltipWindow { this, 600 };

    // --- Header, on both tabs ------------------------------------------------------
    juce::Label titleLabel;
    IconButton previousPresetButton, nextPresetButton, undoButton, redoButton;
    juce::ComboBox presetBox;
    juce::TextButton revertButton, copyButton;
    AbButton abButton;
    // Bypass is the same parameter the host's own Bypass uses (ADR-018); Mono
    // Preview is a monitoring aid (ADR-009).
    juce::TextButton bypassButton, monoPreviewButton;
    std::unique_ptr<ButtonAttachment> bypassAttachment, monoPreviewAttachment;

    /**
     * The factory preset last picked, or -1. The name lives in the plugin
     * state and this only mirrors it, so that it survives closing the editor,
     * reloading the project, undo and A/B.
     */
    int currentPresetIndex = -1;

    // --- Control panel ----------------------------------------------------------------
    juce::TextButton basicTabButton, detailTabButton;
    int currentPage = 0;

    /** What is driving the orbit right now (spec 03 §3.1 / §3.4). */
    juce::Label transportStatusLabel;

    Knob rateKnob, radiusKnob, depthKnob, mixKnob;

    juce::Label motionHeading, spaceHeading, mixHeading;
    Knob symmetryKnob, startPhaseKnob, stereoPreserveKnob, twistKnob, bassAnchorKnob, coreKnob, outputKnob;
    Choice division, phaseMode, direction, character;
    juce::ToggleButton syncButton, autoGainButton, nullCoreButton;
    std::unique_ptr<ButtonAttachment> syncAttachment, autoGainAttachment, nullCoreAttachment;

    juce::Label warningLabel;

    juce::Rectangle<int> panelBounds;
    std::array<int, 2> groupDividers {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DNAOrbitAudioProcessorEditor)
};
