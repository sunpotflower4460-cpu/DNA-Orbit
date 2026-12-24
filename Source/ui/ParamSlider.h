#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DnaLookAndFeel.h"

namespace dnaorbit::ui
{
    /**
     * The normalised value a relative step away - but at least one interval, or
     * small steps would be rounded away where a skewed range is densest.
     */
    inline float steppedValue (const juce::RangedAudioParameter& parameter, float normalisedStep)
    {
        const auto& range = parameter.getNormalisableRange();
        const float from = parameter.convertFrom0to1 (parameter.getValue());
        float to = parameter.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, parameter.getValue() + normalisedStep));
        if (std::abs (to - from) < 0.5f * range.interval)
            to = juce::jlimit (range.start, range.end, from + std::copysign (range.interval, normalisedStep));
        return parameter.convertTo0to1 (to);
    }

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

            stepBy ((float) change);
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
        void stepBy (float normalisedStep)
        {
            const ScopedDragNotification gesture { *this };
            setValue (parameter->convertFrom0to1 (steppedValue (*parameter, normalisedStep)), juce::sendNotificationSync);
        }

        /**
         * JUCE's own handler steps by the slider's interval, which here is the
         * display precision: a screen reader would need 10,000 presses to cross
         * a knob. This one steps by 1% of the travel.
         */
        class ValueInterface : public juce::AccessibilityValueInterface
        {
        public:
            explicit ValueInterface (ParamSlider& s) : slider (s) {}

            bool isReadOnly() const override                 { return false; }
            double getCurrentValue() const override          { return slider.getValue(); }
            juce::String getCurrentValueAsString() const override { return slider.getTextFromValue (slider.getValue()); }
            void setValueAsString (const juce::String& text) override { setValue (slider.getValueFromText (text)); }
            void setValue (double value) override
            {
                const ScopedDragNotification gesture { slider };
                slider.setValue (value, juce::sendNotificationSync);
            }

            AccessibleValueRange getRange() const override
            {
                const double here = slider.valueToProportionOfLength (slider.getValue());
                const double there = here + (here < 0.99 ? 0.01 : -0.01);
                return { { slider.getMinimum(), slider.getMaximum() },
                         juce::jmax (slider.getInterval(), std::abs (slider.proportionOfLengthToValue (there) - slider.getValue())) };
            }

        private:
            ParamSlider& slider;
        };

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            return std::make_unique<juce::AccessibilityHandler> (
                *this, juce::AccessibilityRole::slider,
                juce::AccessibilityActions().addAction (juce::AccessibilityActionType::showMenu, [this] { showContextMenu(); }),
                juce::AccessibilityHandler::Interfaces { std::make_unique<ValueInterface> (*this) });
        }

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
