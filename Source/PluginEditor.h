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

    static constexpr int minWidth = 780, minHeight = 540, maxWidth = 1600, maxHeight = 1200;
    static constexpr int defaultWidth = 940, defaultHeight = 660;
    /** What unfolding the fine adjustments adds to the window, where the screen has room for it. */
    static constexpr int foldoutHeight = 224;
    static constexpr int minHeightUnfolded = 700;

    /** Unfolds or folds away the fine adjustments, as the button does. */
    void setUnfolded (bool shouldBeUnfolded);
    bool isUnfolded() const noexcept { return unfolded; }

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

    /** The bar that folds the fine adjustments in and out: a triangle and a caption. */
    struct FoldButton : juce::Button
    {
        FoldButton() : juce::Button ("fold") {}
        void paintButton (juce::Graphics&, bool isHighlighted, bool isDown) override;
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
    void setUpMainControls();
    void setUpFoldout();

    void layOutHeader (juce::Rectangle<int>);
    void layOutKnobs (juce::Rectangle<int> row, std::initializer_list<Knob*>);
    void layOutFoldout (juce::Rectangle<int>);

    /** Shows or hides what belongs to the foldout, without touching the window. */
    void showFoldout (bool shouldBeUnfolded);

    /** Child ValueTree holding editor-only state (foldout, window size); see Parameters.h. */
    juce::ValueTree uiStateTree() const;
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

    DNAOrbitAudioProcessor& processorRef;

    dnaorbit::ui::DnaLookAndFeel lookAndFeel;
    dnaorbit::ui::HelixView3D helixView;
    dnaorbit::ui::ReadoutPanel readouts;
    juce::TooltipWindow tooltipWindow { this, 600 };

    // --- Header ------------------------------------------------------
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
    Knob rateKnob, sizeKnob, trailKnob, outputKnob;

    /** What is driving the motion right now (spec 03 §3.1 / §3.4). */
    juce::Label transportStatusLabel;

    // --- Foldout --------------------------------------------------------------------------
    bool unfolded = false;
    int  heightAddedByFoldout = foldoutHeight;
    FoldButton foldButton;
    juce::TextButton realShapeButton;

    std::array<juce::Label, 4> headings;
    std::array<int, 3> groupDividers {};
    int foldoutTop = 0;

    Knob strandAngleKnob, pairsPerTurnKnob, riseKnob, strandSpeedKnob, entryKnob, headAmountKnob, headSizeKnob, startPhaseKnob;
    Choice handedness, readDirection, orientation, division, phaseMode, direction;
    juce::ToggleButton syncButton, autoGainButton;
    std::unique_ptr<ButtonAttachment> syncAttachment, autoGainAttachment;

    juce::Rectangle<int> panelBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DNAOrbitAudioProcessorEditor)
};
