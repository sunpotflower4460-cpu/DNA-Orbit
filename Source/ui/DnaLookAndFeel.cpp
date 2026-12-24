#include "DnaLookAndFeel.h"

namespace dnaorbit::ui
{
    namespace
    {
        juce::TextLayout layOutTooltip (const juce::String& text)
        {
            constexpr float maxWidth = 340.0f;
            juce::AttributedString string;
            string.setJustification (juce::Justification::centredLeft);
            string.setLineSpacing (2.0f);
            string.append (text, DnaLookAndFeel::uiFont (13.0f), DnaLookAndFeel::textColour());

            juce::TextLayout layout;
            layout.createLayoutWithBalancedLineLengths (string, maxWidth);
            return layout;
        }
    }

    DnaLookAndFeel::DnaLookAndFeel()
    {
        setDefaultSansSerifTypefaceName (japaneseTypefaceName());

        setColour (juce::ResizableWindow::backgroundColourId, backgroundColour());
        setColour (juce::Slider::thumbColourId, strandAColour());
        setColour (juce::Slider::rotarySliderFillColourId, strandAColour());
        setColour (juce::Slider::rotarySliderOutlineColourId, panelColour());
        setColour (juce::Slider::textBoxTextColourId, textColour());
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxHighlightColourId, strandAColour().withAlpha (0.4f));
        setColour (juce::Label::textColourId, textColour());
        setColour (juce::Label::textWhenEditingColourId, textColour());
        setColour (juce::TextEditor::focusedOutlineColourId, strandAColour());
        setColour (juce::CaretComponent::caretColourId, strandAColour());
        setColour (juce::ToggleButton::textColourId, textColour());
        setColour (juce::ToggleButton::tickColourId, strandAColour());
        setColour (juce::TextButton::buttonColourId, controlColour());
        setColour (juce::TextButton::buttonOnColourId, strandAColour());
        setColour (juce::TextButton::textColourOffId, textColour());
        setColour (juce::TextButton::textColourOnId, backgroundColour());
        setColour (juce::ComboBox::backgroundColourId, controlColour());
        setColour (juce::ComboBox::textColourId, textColour());
        setColour (juce::ComboBox::outlineColourId, outlineColour());
        setColour (juce::PopupMenu::backgroundColourId, panelColour());
        setColour (juce::PopupMenu::textColourId, textColour());
        setColour (juce::PopupMenu::headerTextColourId, strandAColour());
        setColour (juce::PopupMenu::highlightedBackgroundColourId, strandAColour().withAlpha (0.25f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    // --- Fonts --------------------------------------------------------------------

    juce::String DnaLookAndFeel::japaneseTypefaceName()
    {
       #if JUCE_MAC || JUCE_IOS
        return "Hiragino Sans";
       #elif JUCE_WINDOWS
        return "Yu Gothic UI";
       #else
        return "Noto Sans CJK JP";
       #endif
    }

    juce::Font DnaLookAndFeel::uiFont (float height, bool bold)
    {
        auto options = juce::FontOptions().withName (japaneseTypefaceName()).withHeight (height);

       #if JUCE_MAC || JUCE_IOS
        // Hiragino names its weights W0-W9; it has no style called "Bold".
        options = options.withStyle (bold ? "W6" : "W3");
       #else
        if (bold)
            options = options.withStyle ("Bold");
       #endif

        return juce::Font (options);
    }

    // Labels here are always given a uiFont() already.
    juce::Font DnaLookAndFeel::getLabelFont (juce::Label& label) { return label.getFont(); }

    juce::Font DnaLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
    {
        return uiFont (juce::jmin (13.0f, (float) buttonHeight * 0.6f));
    }

    juce::Font DnaLookAndFeel::getComboBoxFont (juce::ComboBox& box)
    {
        return uiFont (juce::jmin (13.0f, (float) box.getHeight() * 0.65f));
    }

    juce::Font DnaLookAndFeel::getPopupMenuFont()                 { return uiFont (14.0f); }
    juce::Font DnaLookAndFeel::getSliderPopupFont (juce::Slider&) { return uiFont (13.0f); }

    // --- Slider --------------------------------------------------------------------

    void DnaLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPosProportional, float rotaryStartAngle, float rotaryEndAngle,
                                           juce::Slider& slider)
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight(), 124.0f) * 0.5f;
        if (radius < 6.0f)
            return;

        const auto centre = bounds.getCentre();
        const auto angleAt = [&] (float proportion)
        {
            return rotaryStartAngle + proportion * (rotaryEndAngle - rotaryStartAngle);
        };

        const bool active = slider.isMouseOverOrDragging();
        const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
        const float arcRadius = radius - 2.0f;
        const float arcThickness = juce::jlimit (2.5f, 5.0f, radius * 0.11f);
        const juce::PathStrokeType stroke { arcThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded };

        const auto strokeArc = [&] (float from, float to, juce::Colour colour)
        {
            juce::Path arc;
            arc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, from, to, true);
            g.setColour (colour);
            g.strokePath (arc, stroke);
        };

        strokeArc (rotaryStartAngle, rotaryEndAngle, controlColour());

        const float origin = juce::jlimit (0.0f, 1.0f, (float) slider.getProperties().getWithDefault (arcOriginProperty, 0.0f));
        if (std::abs (sliderPosProportional - origin) > 0.002f)
            strokeArc (angleAt (juce::jmin (origin, sliderPosProportional)),
                       angleAt (juce::jmax (origin, sliderPosProportional)),
                       active ? accent.brighter (0.25f) : accent);

        // The cap.
        const float capRadius = radius * 0.74f;
        const auto cap = juce::Rectangle<float> (capRadius * 2.0f, capRadius * 2.0f).withCentre (centre);
        const auto base = active ? controlColour().brighter (0.14f) : controlColour();
        g.setGradientFill ({ base.brighter (0.18f), centre.x, cap.getY(), base.darker (0.45f), centre.x, cap.getBottom(), false });
        g.fillEllipse (cap);
        g.setColour (outlineColour().withAlpha (active ? 1.0f : 0.7f));
        g.drawEllipse (cap.reduced (0.5f), 1.0f);

        juce::Path pointer;
        const float pointerWidth = juce::jlimit (2.0f, 4.0f, radius * 0.08f);
        pointer.addRoundedRectangle (-pointerWidth * 0.5f, -capRadius * 0.88f, pointerWidth, capRadius * 0.46f, pointerWidth * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.95f));
        g.fillPath (pointer, juce::AffineTransform::rotation (angleAt (sliderPosProportional)).translated (centre));
    }

    juce::Label* DnaLookAndFeel::createSliderTextBox (juce::Slider& slider)
    {
        auto* label = LookAndFeel_V4::createSliderTextBox (slider);
        label->setFont (uiFont (13.0f));
        label->setBorderSize ({ 0, 2, 0, 2 });
        label->setColour (juce::Label::backgroundWhenEditingColourId, backgroundColour());
        label->setColour (juce::TextEditor::backgroundColourId, backgroundColour());
        return label;
    }

    // --- Combo box and menus ----------------------------------------------------------

    void DnaLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
    {
        const auto area = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
        const bool active = box.isMouseOver (true) || box.isPopupActive();

        g.setColour (box.findColour (juce::ComboBox::backgroundColourId).brighter (active ? 0.14f : 0.0f));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (box.hasKeyboardFocus (true) ? strandAColour() : box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (area, 5.0f, 1.0f);

        juce::Path arrow;
        const float ax = area.getRight() - 12.0f, ay = area.getCentreY();
        arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
        arrow.lineTo (ax, ay + 2.5f);
        arrow.lineTo (ax + 4.0f, ay - 2.0f);
        g.setColour (textColour().withAlpha (0.8f));
        g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void DnaLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
    {
        label.setBounds (box.getLocalBounds().withTrimmedLeft (4).withTrimmedRight (20));
        label.setBorderSize ({ 0, 4, 0, 0 });
        label.setFont (getComboBoxFont (box));
    }

    void DnaLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
    {
        g.setFont (uiFont (12.0f, true));
        g.setColour (findColour (juce::PopupMenu::headerTextColourId));
        g.drawFittedText (name, area.withTrimmedLeft (12).withTrimmedBottom (2), juce::Justification::bottomLeft, 1);
    }

    // --- Buttons -----------------------------------------------------------------------

    void DnaLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour,
                                               bool isHighlighted, bool isDown)
    {
        const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
        const float alpha = button.isEnabled() ? 1.0f : 0.45f;
        const auto fill = isDown ? colour.brighter (0.25f) : isHighlighted ? colour.brighter (0.12f) : colour;

        g.setColour (fill.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (button.hasKeyboardFocus (true) ? strandAColour() : outlineColour().withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (area, 5.0f, 1.0f);
    }

    void DnaLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool isHighlighted, bool)
    {
        const bool on = button.getToggleState();
        const auto accent = button.findColour (juce::ToggleButton::tickColourId);
        auto area = button.getLocalBounds().toFloat();

        const auto box = juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ area.getX() + 9.0f, area.getCentreY() });
        g.setColour (on ? accent : isHighlighted ? controlColour().brighter (0.15f) : controlColour());
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (button.hasKeyboardFocus (true) ? juce::Colours::white : on ? accent : outlineColour());
        g.drawRoundedRectangle (box, 4.0f, 1.0f);

        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + 4.0f, box.getCentreY() + 0.5f);
            tick.lineTo (box.getX() + 7.0f, box.getBottom() - 4.5f);
            tick.lineTo (box.getRight() - 3.5f, box.getY() + 4.5f);
            g.setColour (backgroundColour());
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        g.setColour (button.findColour (juce::ToggleButton::textColourId));
        g.setFont (uiFont (12.0f));
        g.drawFittedText (button.getButtonText(), button.getLocalBounds().withTrimmedLeft (22),
                          juce::Justification::centredLeft, 1, 0.8f);
    }

    // --- Tooltip -------------------------------------------------------------------------

    juce::Rectangle<int> DnaLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> position,
                                                           juce::Rectangle<int> parentArea)
    {
        const auto layout = layOutTooltip (text);
        const int w = juce::roundToInt (std::ceil (layout.getWidth())) + 22;
        const int h = juce::roundToInt (std::ceil (layout.getHeight())) + 16;

        return juce::Rectangle<int> (position.x > parentArea.getCentreX() ? position.x - (w + 12) : position.x + 24,
                                     position.y > parentArea.getCentreY() ? position.y - (h + 6) : position.y + 6,
                                     w, h)
                   .constrainedWithin (parentArea);
    }

    void DnaLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
    {
        const auto area = juce::Rectangle<int> (width, height).toFloat();
        g.fillAll (controlColour());
        g.setColour (outlineColour().brighter (0.2f));
        g.drawRect (area, 1.0f);
        layOutTooltip (text).draw (g, area.reduced (11.0f, 8.0f));
    }
}
