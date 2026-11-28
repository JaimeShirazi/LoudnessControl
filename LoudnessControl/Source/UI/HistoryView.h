#pragma once

#include "UiCommon.h"
#include "../Parameters.h"
#include <array>

namespace loudness::ui
{
class HistoryView : public juce::Component
{
public:
    explicit HistoryView(const Fonts& fontsToUse) : fonts(fontsToUse) {}

    void setThresholds(double target, double silence, bool enabled)
    {
        if (targetLUFS == target && silenceLUFS == silence && silenceEnabled == enabled) return;
        targetLUFS = target;
        silenceLUFS = silence;
        silenceEnabled = enabled;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(colours::plot);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
        auto plot = bounds.reduced(8.0f);
        if (plot.isEmpty()) return;

        // Static illustration only: no timer, audio reads or DSP.
        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(plot.toNearestInt());
        g.setColour(colours::border.withAlpha(0.45f));
        for (int i = 1; i < 10; ++i)
        {
            const auto y = plot.getY() + plot.getHeight() * i / 10.0f;
            g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
        }
        for (int i = 1; i < 8; ++i)
        {
            const auto x = plot.getX() + plot.getWidth() * i / 8.0f;
            g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        }

        const auto yForLUFS = [&plot](double value)
        {
            const auto low = parameters::spec(parameters::DialId::silence).minimum;
            const auto high = parameters::spec(parameters::DialId::target).maximum;
            return plot.getY() + plot.getHeight() * static_cast<float>(
                juce::jlimit(0.0, 1.0, (high - value) / (high - low)));
        };
        const auto targetY = yForLUFS(targetLUFS);
        const auto silenceY = silenceEnabled ? yForLUFS(silenceLUFS) : plot.getBottom();
        constexpr std::array<float, 24> points {
            0.40f, 0.41f, 0.43f, 0.47f, 0.31f, 0.35f, 0.41f, 0.45f,
            0.49f, 0.55f, 0.56f, 0.33f, 0.35f, 0.32f, 0.37f, 0.29f,
            0.32f, 0.44f, 0.47f, 0.46f, 0.52f, 0.45f, 0.42f, 0.40f
        };
        juce::Path line;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto x = plot.getX() + plot.getWidth() * static_cast<float>(i)
                                                    / static_cast<float>(points.size() - 1);
            // Preserve the illustrative signal in LUFS, not as a live audio measurement.
            const auto y = yForLUFS(-14.0 - (points[i] - 0.34) * (26.0 / 0.42));
            if (i == 0) line.startNewSubPath(x, y); else line.lineTo(x, y);
        }
        auto area = line;
        area.lineTo(plot.getRight(), silenceY);
        area.lineTo(plot.getX(), silenceY);
        area.closeSubPath();
        {
            juce::Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(plot.withBottom(silenceY).toNearestInt());
            g.setColour(colours::pregain.withAlpha(0.18f));
            g.fillPath(area);
            g.setColour(colours::pregain);
            g.strokePath(line, juce::PathStrokeType(2.0f));
        }
        g.setColour(colours::target);
        g.drawLine(plot.getX(), targetY, plot.getRight(), targetY, 1.5f);
        g.setFont(fonts.make(14.0f));
        if (silenceEnabled)
        {
            g.setColour(colours::silence);
            g.drawLine(plot.getX(), silenceY, plot.getRight(), silenceY, 1.5f);
            if (plot.getBottom() - silenceY >= 24.0f)
                g.drawFittedText("Excluded from sample window",
                    plot.withY(silenceY + 4.0f).withHeight(24.0f).toNearestInt(),
                    juce::Justification::centredLeft, 1);
        }
        g.setColour(colours::text.withAlpha(0.65f));
        g.drawFittedText("History preview (placeholder)",
            plot.withHeight(26.0f).toNearestInt(), juce::Justification::centredLeft, 1);
    }
private:
    const Fonts& fonts;
    double targetLUFS = parameters::spec(parameters::DialId::target).defaultValue;
    double silenceLUFS = parameters::spec(parameters::DialId::silence).defaultValue;
    bool silenceEnabled = parameters::spec(parameters::ToggleId::silenceEnabled).defaultValue;
};
}
