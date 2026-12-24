#include "ReadoutPanel.h"

namespace dnaorbit::ui
{
    namespace
    {
        constexpr float meterFloorDb = -60.0f;
        constexpr float meterTopDb = 6.0f;

        juce::String signedNumber (float value, int decimals)
        {
            // Decide the sign after rounding, so nothing ever reads "-0.000".
            const auto digits = juce::String (std::abs (value), decimals);
            const bool isZero = ! digits.containsAnyOf ("123456789");
            return (isZero ? " " : value > 0.0f ? "+" : "-") + digits;
        }
    }

    void ReadoutPanel::Meter::push (float peak, double nowMs, double elapsedSeconds)
    {
        const float db = juce::Decibels::gainToDecibels (std::isfinite (peak) ? peak : 0.0f, -100.0f);
        shownDb = juce::jmax (db, shownDb - (float) (26.0 * elapsedSeconds));

        if (db >= heldDb || nowMs > holdUntilMs)
        {
            heldDb = juce::jmax (db, shownDb);
            holdUntilMs = nowMs + 1500.0;
        }

        if (peak > 1.0f)
            clippedUntilMs = holdUntilMs = nowMs + 2500.0; // together: the text shows both
    }

    void ReadoutPanel::update (const Data& newData)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double elapsed = juce::jlimit (0.0, 0.5, (now - lastUpdateMs) * 0.001);
        lastUpdateMs = now;

        data = newData;
        left.push (data.peakLeft, now, elapsed);
        right.push (data.peakRight, now, elapsed);
        repaint();
    }

    juce::String ReadoutPanel::describe() const
    {
        const float held = juce::jmax (left.heldDb, right.heldDb);
        return (data.axisLocked ? jp ("中心軸 固定") : jp ("中心軸 ゆらぎ"))
             + jp ("、1周 ") + juce::String (data.secondsPerTurn, 2) + jp (" 秒、左右の相関 ") + signedNumber (data.correlation, 2)
             + jp ("、出力 ") + (held <= meterFloorDb ? jp ("無音") : signedNumber (held, 1) + " dB");
    }

    std::unique_ptr<juce::AccessibilityHandler> ReadoutPanel::createAccessibilityHandler()
    {
        // Everything here is painted, so a screen reader needs it as text.
        struct Text : juce::AccessibilityTextValueInterface
        {
            explicit Text (const ReadoutPanel& p) : panel (p) {}
            bool isReadOnly() const override { return true; }
            juce::String getCurrentValueAsString() const override { return panel.describe(); }
            void setValueAsString (const juce::String&) override {}
            const ReadoutPanel& panel;
        };
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText, juce::AccessibilityActions(),
                                                             juce::AccessibilityHandler::Interfaces { std::make_unique<Text> (*this) });
    }

    void ReadoutPanel::paint (juce::Graphics& g)
    {
        const auto text = DnaLookAndFeel::textColour();
        const auto dim = DnaLookAndFeel::dimTextColour();
        const double now = juce::Time::getMillisecondCounterHiRes();

        g.setColour (DnaLookAndFeel::panelColour());
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

        auto area = getLocalBounds().reduced (12, 9);

        // Spread over whatever height there is, up to a point.
        constexpr int contentHeight = 214;
        const int gap = juce::jlimit (0, 26, (area.getHeight() - contentHeight) / 4);

        const auto row = [&] (const juce::String& name, const juce::String& value, juce::Colour valueColour)
        {
            const auto line = area.removeFromTop (17);
            g.setFont (DnaLookAndFeel::uiFont (12.0f));
            g.setColour (dim);
            g.drawText (name, line, juce::Justification::centredLeft);
            g.setColour (valueColour);
            g.drawText (value, line, juce::Justification::centredRight);
        };

        // --- Axis ------------------------------------------------------------------
        {
            auto line = area.removeFromTop (22);
            const auto colour = data.axisLocked ? DnaLookAndFeel::centreLockedColour() : DnaLookAndFeel::centreDriftColour();
            const auto mark = line.removeFromLeft (17).toFloat().withSizeKeepingCentre (10.0f, 10.0f).translated (-3.0f, 0.0f);
            g.setColour (colour);
            // A full disc for fixed, a hollow one for drifting: not colour alone.
            if (data.axisLocked)
                g.fillEllipse (mark);
            else
                g.drawEllipse (mark.reduced (1.0f), 2.0f);
            g.setFont (DnaLookAndFeel::uiFont (14.0f, true));
            g.drawText (data.axisLocked ? jp ("中心軸 固定") : jp ("中心軸 ゆらぎ"), line, juce::Justification::centredLeft);
        }
        area.removeFromTop (gap);

        // --- Orbit time ---------------------------------------------------------------
        {
            const auto line = area.removeFromTop (26);
            g.setFont (DnaLookAndFeel::uiFont (12.0f));
            g.setColour (dim);
            g.drawText (jp ("1周"), line, juce::Justification::centredLeft);
            g.setFont (DnaLookAndFeel::uiFont (18.0f, true));
            g.setColour (text);
            const float seconds = data.secondsPerTurn;
            g.drawText (seconds > 0.0f ? juce::String (seconds, seconds < 10.0f ? 2 : 1) + jp (" 秒") : juce::String ("-"),
                        line, juce::Justification::centredRight);
        }
        area.removeFromTop (gap);

        // --- Geometry: +x, -x and their midpoint, literally -----------------------------
        const auto axisColour = data.axisLocked ? text : DnaLookAndFeel::centreDriftColour();
        row (jp ("Aの位置"), signedNumber (data.panA, 3), DnaLookAndFeel::strandAColour());
        row (jp ("Bの位置"), signedNumber (data.panB, 3), DnaLookAndFeel::strandBColour());
        row (jp ("中心"), signedNumber (data.centre, 3), axisColour);
        row (jp ("位相のずれ"), signedNumber (data.phaseErrorDegrees, 1) + jp ("°"), axisColour);
        area.removeFromTop (gap);

        // --- Correlation ------------------------------------------------------------------
        {
            const auto c = data.correlation;
            const auto word = c < -0.2f ? jp ("逆相ぎみ") : c < 0.3f ? jp ("とても広い")
                            : c < 0.8f  ? jp ("広がりあり") : jp ("モノに近い");
            const auto colour = c < -0.2f ? DnaLookAndFeel::warningColour() : text;
            row (jp ("左右の相関"), signedNumber (c, 2), colour);

            const auto bar = area.removeFromTop (9).toFloat().withSizeKeepingCentre ((float) area.getWidth(), 5.0f);
            g.setColour (DnaLookAndFeel::controlColour());
            g.fillRoundedRectangle (bar, 2.5f);
            g.setColour (dim.withAlpha (0.7f));
            g.fillRect (juce::Rectangle<float> (1.0f, 9.0f).withCentre (bar.getCentre()));
            const float x = juce::jmap (c, -1.0f, 1.0f, bar.getX() + 4.0f, bar.getRight() - 4.0f);
            g.setColour (colour);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ x, bar.getCentreY() }));

            g.setFont (DnaLookAndFeel::uiFont (11.0f));
            g.setColour (colour.withMultipliedAlpha (0.85f));
            g.drawText (word, area.removeFromTop (15), juce::Justification::centredRight);
        }
        area.removeFromTop (gap);

        // --- Output level --------------------------------------------------------------------
        const bool clipped = now < juce::jmax (left.clippedUntilMs, right.clippedUntilMs);
        const float held = juce::jmax (left.heldDb, right.heldDb);
        row (jp ("出力"),
             clipped ? jp ("0dB超え ") + signedNumber (held, 1)
                     : held <= meterFloorDb ? jp ("無音") : signedNumber (held, 1) + " dB",
             clipped ? DnaLookAndFeel::warningColour() : text);

        for (const auto* meter : { &left, &right })
        {
            auto line = area.removeFromTop (11);
            g.setFont (DnaLookAndFeel::uiFont (11.0f));
            g.setColour (dim);
            g.drawText (meter == &left ? "L" : "R", line.removeFromLeft (12), juce::Justification::centredLeft);

            const auto bar = line.toFloat().withSizeKeepingCentre ((float) line.getWidth(), 6.0f);
            const auto xAt = [&] (float db)
            {
                return juce::jmap (juce::jlimit (meterFloorDb, meterTopDb, db), meterFloorDb, meterTopDb, bar.getX(), bar.getRight());
            };

            g.setColour (DnaLookAndFeel::controlColour());
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (now < meter->clippedUntilMs ? DnaLookAndFeel::warningColour() : DnaLookAndFeel::strandAColour());
            if (meter->shownDb > meterFloorDb)
                g.fillRoundedRectangle (bar.withRight (xAt (meter->shownDb)), 3.0f);
            g.setColour (text.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (1.0f, 8.0f).withCentre ({ xAt (0.0f), bar.getCentreY() }));
        }
    }
}
