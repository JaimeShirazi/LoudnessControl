#pragma once

#include "UiCommon.h"

namespace loudness::ui
{
class AnchoredBubble : public juce::Component
{
public:
    enum class Style { standard, tip };

    explicit AnchoredBubble(Style styleToUse = Style::standard) : style(styleToUse)
    {
        setInterceptsMouseClicks(false, false);
    }

protected:
    void positionAbove(const juce::Component& panel, const juce::Component& button, int bodyHeight)
    {
        const auto& parent = *getParentComponent();
        const auto panelArea = parent.getLocalArea(&panel, panel.getLocalBounds());
        const auto buttonArea = parent.getLocalArea(&button, button.getLocalBounds());
        pointerX = static_cast<float>(buttonArea.getCentreX() - panelArea.getX());
        const int height = bodyHeight + pointerHeight;
        setBounds(panelArea.getX(), buttonArea.getY() - height, panelArea.getWidth(), height);
        repaint();
    }

    juce::Rectangle<int> getBodyBounds() const { return getLocalBounds().withTrimmedBottom(pointerHeight); }

    juce::Colour textColour() const { return style == Style::tip ? juce::Colours::black : colours::text; }

    void paint(juce::Graphics& g) override
    {
        const auto outer = getLocalBounds().toFloat().reduced(0.5f);
        juce::Path bubble;
        bubble.addBubble(getBodyBounds().toFloat().reduced(0.5f), outer,
                         { pointerX, outer.getBottom() - 0.5f }, 7.0f, 7.0f);
        g.setColour(style == Style::tip ? tipBackground : colours::panel);
        g.fillPath(bubble);
        g.setColour(style == Style::tip ? tipOutline : colours::neutral.withAlpha(0.72f));
        g.strokePath(bubble, juce::PathStrokeType(1.0f));
    }

private:
    static constexpr int pointerHeight = 10;
    static inline const auto tipBackground = colours::silence.interpolatedWith(juce::Colours::white, 0.62f);
    static inline const auto tipOutline = colours::silence.darker(0.8f);
    const Style style;
    float pointerX = 0.0f;
};
}
