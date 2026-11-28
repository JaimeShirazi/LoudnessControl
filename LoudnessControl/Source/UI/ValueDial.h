#pragma once

#include "UiCommon.h"
#include <utility>

namespace loudness::ui
{
class ValueDial : public juce::Component
{
public:
    enum class Shape { radial, vertical };

    struct Style
    {
        Shape shape = Shape::radial;
        juce::Colour accent = colours::neutral;
        juce::String units;
        int decimalPlaces = 0;
    };

    ValueDial(const Fonts& fontsToUse, juce::String titleToUse, Style styleToUse)
        : fonts(fontsToUse), title(std::move(titleToUse)),
          face(fonts, std::move(styleToUse))
    {
        setName(title);
        face.setName(title);
        addAndMakeVisible(face);
        face.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        face.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        face.setRotaryParameters(juce::MathConstants<float>::pi,
                                  3.0f * juce::MathConstants<float>::pi, true);
        face.setNumDecimalPlacesToDisplay(face.style.decimalPlaces);
        face.setTextValueSuffix(face.style.units);
        // The native Slider owns the value, but editing is opt-in for this prototype.
        setEditingEnabled(false);
    }

    void setRange(double minimum, double maximum, double step = 0.0)
    {
        jassert(maximum > minimum);
        if (maximum <= minimum) return;
        face.setRange(minimum, maximum, step);
        face.setNumDecimalPlacesToDisplay(face.style.decimalPlaces);
        face.repaint();
    }

    void setValue(double value, juce::NotificationType notification = juce::dontSendNotification)
    {
        face.setValue(value, notification);
        face.repaint();
    }

    double getValue() const { return face.getValue(); }

    void setEditingEnabled(bool enabled)
    {
        editingEnabled = enabled;
        face.setEnabled(enabled);
        face.setWantsKeyboardFocus(enabled);
        face.setInterceptsMouseClicks(enabled, enabled);
        face.repaint();
    }

    bool isEditingEnabled() const { return editingEnabled; }

    // The next iteration can bind APVTS SliderAttachment to this exact Slider.
    juce::Slider& getSlider() { return face; }
    const juce::Slider& getSlider() const { return face; }

    void paint(juce::Graphics& g) override
    {
        g.setColour(colours::text);
        g.setFont(fonts.make(face.style.shape == Shape::radial ? 21.0f : 15.0f));
        g.drawFittedText(title, getLocalBounds().removeFromTop(labelHeight()),
                         juce::Justification::centred, 1);
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        bounds.removeFromTop(labelHeight());
        face.setBounds(bounds.reduced(3));
    }

private:
    class Face final : public juce::Slider
    {
    public:
        Face(const Fonts& fontsToUse, Style styleToUse)
            : style(std::move(styleToUse)), fonts(fontsToUse) {}

        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced(3.0f);
            if (bounds.isEmpty()) return;
            const auto value = juce::jlimit(0.0, 1.0,
                                            valueToProportionOfLength(getValue()));
            const auto amount = static_cast<float>(value);
            if (style.shape == Shape::radial)
                drawRadial(g, bounds, amount);
            else
                drawVertical(g, bounds, amount);
        }

        Style style;

    private:
        void drawRadial(juce::Graphics& g, juce::Rectangle<float> bounds, float amount)
        {
            const auto centre = bounds.getCentre();
            const auto diameter = juce::jmin(bounds.getWidth(), bounds.getHeight());
            const auto thickness = diameter * 0.065f;
            const auto radius = (diameter - thickness) * 0.5f;
            const juce::Rectangle<float> disc(centre.x - radius, centre.y - radius,
                                               2.0f * radius, 2.0f * radius);
            g.setColour(colours::plot);
            g.fillEllipse(disc);
            g.setColour(colours::track);
            g.drawEllipse(disc, thickness);

            g.setColour(style.accent);
            if (amount >= 1.0f)
                g.drawEllipse(disc, thickness);
            else if (amount > 0.0f)
            {
                juce::Path arc;
                constexpr auto pi = juce::MathConstants<float>::pi;
                arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f,
                                  pi, pi + juce::MathConstants<float>::twoPi * amount, true);
                g.strokePath(arc, juce::PathStrokeType(thickness,
                             juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            drawValue(g, disc.reduced(thickness + 3.0f), diameter * 0.18f, style.accent);
            if (hasKeyboardFocus(false))
            {
                g.setColour(colours::text.withAlpha(0.8f));
                g.drawEllipse(disc.reduced(thickness), 1.0f);
            }
        }

        void drawVertical(juce::Graphics& g, juce::Rectangle<float> bounds, float amount)
        {
            // Slight stadium, approximately 1.2:1, not a long horizontal slider.
            const auto height = juce::jmin(bounds.getHeight(), bounds.getWidth() / 1.2f);
            const auto shapeBounds = bounds.withSizeKeepingCentre(height * 1.2f, height);
            const auto radius = height * 0.5f;
            juce::Path stadium;
            stadium.addRoundedRectangle(shapeBounds, radius);
            g.setColour(colours::plot);
            g.fillPath(stadium);

            if (amount > 0.0f)
            {
                juce::Graphics::ScopedSaveState save(g);
                g.reduceClipRegion(stadium);
                g.setColour(style.accent.withAlpha(0.30f));
                g.fillRect(shapeBounds.withTrimmedTop(height * (1.0f - amount)));
            }
            g.setColour(style.accent);
            g.strokePath(stadium, juce::PathStrokeType(2.0f));
            drawValue(g, shapeBounds.reduced(6.0f, 2.0f), height * 0.29f, colours::text);
            if (hasKeyboardFocus(false))
            {
                g.setColour(colours::text);
                g.drawRoundedRectangle(shapeBounds.reduced(3.0f), juce::jmax(0.0f, radius - 3.0f), 1.0f);
            }
        }

        void drawValue(juce::Graphics& g, juce::Rectangle<float> bounds,
                       float fontHeight, juce::Colour colour)
        {
            g.setColour(colour);
            g.setFont(fonts.make(fontHeight));
            g.drawFittedText(getTextFromValue(getValue()), bounds.toNearestInt(),
                             juce::Justification::centred, 1, 0.6f);
        }

        const Fonts& fonts;
    };

    int labelHeight() const { return face.style.shape == Shape::radial ? 28 : 24; }
    const Fonts& fonts;
    juce::String title;
    Face face;
    bool editingEnabled = false;
};
}
