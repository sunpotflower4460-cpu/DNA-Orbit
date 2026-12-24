#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DnaLookAndFeel.h"

namespace dnaorbit::ui
{
    /**
     * A rotary slider bound to one parameter, with the behaviour people expect
     * of a plugin knob: Shift for fine adjustment (also mid-drag, without a
     * jump), double-click or Alt-click to reset, arrow keys, and a right-click
     * menu that includes whatever the host offers for the parameter.
     */
    class ParamSlider : public juce::Slider
    {
    public:
        ParamSlider() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow)
        {
            setWantsKeyboardFocus (true);
            // Clicking must not take the keyboard away from the host (its space
            // bar, above all); Tab still reaches the control.
            setMouseClickGrabsKeyboardFocus (false);
        }

        void attachTo (juce::AudioProcessorValueTreeState& state, const juce::String& parameterID)
        {
            parameter = state.getParameter (parameterID);
            jassert (parameter != nullptr);
            attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterID, *this);

            auto unit = parameter->getLabel();
            if (unit.isNotEmpty() && juce::CharacterFunctions::isLetter (unit[0]))
                unit = " " + unit;

            textFromValueFunction = [this, unit] (double value)
            {
                return parameter->getText (parameter->convertTo0to1 ((float) value), 0) + unit;
            };
            updateText();
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (event.mods.isPopupMenu())
            {
                showContextMenu();
                return;
            }

            if (event.mods.isAltDown())
            {
                resetToDefault();
                return;
            }

            drag = std::make_unique<ScopedDragNotification> (*this);
            position = valueToProportionOfLength (getValue());
            last = event.position;
            event.source.enableUnboundedMouseMovement (true);
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (drag == nullptr)
                return;

            const auto delta = event.position - last;
            last = event.position;
            constexpr double pixelsForFullTravel = 220.0;
            const double fine = event.mods.isShiftDown() ? 0.1 : 1.0;
            position = juce::jlimit (0.0, 1.0, position + fine * (double) (delta.x - delta.y) / pixelsForFullTravel);
            setValue (proportionOfLengthToValue (position), juce::sendNotificationSync);
        }

        void mouseUp (const juce::MouseEvent&) override { drag.reset(); }

        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            drag.reset();
            resetToDefault();
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            const double stepSize = key.getModifiers().isShiftDown() ? 0.001 : 0.01;
            double change = 0.0;

            if (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::rightKey))
                change = stepSize;
            else if (key.isKeyCode (juce::KeyPress::downKey) || key.isKeyCode (juce::KeyPress::leftKey))
                change = -stepSize;
            else
                return false;

            const ScopedDragNotification gesture { *this };
            setValue (proportionOfLengthToValue (juce::jlimit (0.0, 1.0, valueToProportionOfLength (getValue()) + change)),
                      juce::sendNotificationSync);
            return true;
        }

        void focusGained (FocusChangeType) override { repaint(); }
        void focusLost (FocusChangeType) override   { repaint(); }

        void paintOverChildren (juce::Graphics& g) override
        {
            if (hasKeyboardFocus (false))
            {
                g.setColour (DnaLookAndFeel::strandAColour());
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 1.2f);
            }
        }

    private:
        void resetToDefault()
        {
            if (parameter == nullptr)
                return;
            const ScopedDragNotification gesture { *this };
            setValue (parameter->convertFrom0to1 (parameter->getDefaultValue()), juce::sendNotificationSync);
        }

        void showContextMenu()
        {
            juce::PopupMenu menu;
            const juce::Component::SafePointer<ParamSlider> safe { this };

            menu.addItem (jp ("初期値に戻す"), [safe] { if (safe != nullptr) safe->resetToDefault(); });
            menu.addItem (jp ("数値を入力…"), [safe] { if (safe != nullptr) safe->showTextBox(); });

            if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
                if (auto* context = editor->getHostContext())
                    if (const auto hostMenu = context->getContextMenuForParameter (parameter))
                    {
                        menu.addSeparator();
                        const auto hostItems = hostMenu->getEquivalentPopupMenu();
                        for (juce::PopupMenu::MenuItemIterator it { hostItems }; it.next();)
                            menu.addItem (it.getItem());
                    }

            menu.setLookAndFeel (&getLookAndFeel());
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition().withStandardItemHeight (26));
        }

        juce::RangedAudioParameter* parameter = nullptr;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        std::unique_ptr<ScopedDragNotification> drag;
        double position = 0.0;
        juce::Point<float> last;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParamSlider)
    };
}
