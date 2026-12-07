#pragma once

#include "DisplayFrame.h"
#include "../DSP/HistoryQueue.h"

namespace loudness::ui
{
class SpectralView final : public DisplayFrame, private juce::Timer
{
public:
    explicit SpectralView(dsp::HistoryQueue& historyToUse) : history(historyToUse)
    {
        auto& queue = history.spectrum();
        dsp::SpectrumQueue::Frame stale;
        for (unsigned i = 0; i < dsp::SpectrumQueue::capacity && queue.pop(stale); ++i) {}
        queue.setListening(true);
        startTimerHz(dsp::SpectrumQueue::framesPerSecond);
    }

    ~SpectralView() override
    {
        stopTimer();
        history.spectrum().setListening(false);
    }

    void paint(juce::Graphics& g) override
    {
        if (getLocalBounds().toFloat().reduced(0.5f).isEmpty()) return;
        const auto clip = paintDisplayBackground(g);
        if (hasFrame)
        {
            juce::Graphics::ScopedSaveState save(g);
            if (g.reduceClipRegion(clip))
                paintSpectrum(g, clip.getBounds().reduced(1.0f));
        }
        paintDisplayLighting(g);
    }

private:
    using Queue = dsp::SpectrumQueue;
    using Curve = std::array<juce::Point<float>, Queue::bands>;

    void timerCallback() override
    {
        const auto stream = history.currentStream();
        Queue::Frame frame;
        bool received = false;
        // Bound the amount of work even if the host is rendering offline.
        for (unsigned i = 0; i < Queue::capacity && history.spectrum().pop(frame); ++i)
            if (frame.stream == stream)
            {
                latest = frame;
                received = true;
            }
        if (received)
        {
            idle = 0;
            hasFrame = true;
            repaint();
        }
        else if (hasFrame && (latest.stream != stream || ++idle >= 6))
        {
            hasFrame = false;
            repaint();
        }
    }

    static Curve makeCurve(const Queue::Powers& power, juce::Rectangle<float> plot)
    {
        Curve curve;
        for (int i = 0; i < Queue::bands; ++i)
        {
            constexpr float floorDb = -72.0f, ceilingDb = 3.0f;
            const float level = 10.0f * std::log10(std::max(1.0e-8f, power[i]));
            const float fraction = juce::jlimit(0.0f, 1.0f, (level-floorDb)/(ceilingDb-floorDb));
            curve[i] = { plot.getX() + fraction * plot.getWidth(),
                         plot.getY() + plot.getHeight() * i / (Queue::bands-1) };
        }
        return curve;
    }

    static void fillChange(juce::Graphics& g, const Curve& from, const Curve& to, juce::Colour colour)
    {
        juce::Path area;
        area.setUsingNonZeroWinding(false);
        for (int i = 1; i < Queue::bands; ++i)
        {
            if (from[i-1].x == to[i-1].x && from[i].x == to[i].x) continue;
            area.startNewSubPath(from[i-1]);
            area.lineTo(from[i]);
            area.lineTo(to[i]);
            area.lineTo(to[i-1]);
            area.closeSubPath();
        }
        g.setColour(colour.withAlpha(0.48f));
        g.fillPath(area);
    }

    void paintSpectrum(juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        if (plot.isEmpty()) return;
        const auto input = makeCurve(latest.power[Queue::input], plot);
        const auto tonal = makeCurve(latest.power[Queue::tonal], plot);
        const auto output = makeCurve(latest.power[Queue::output], plot);
        fillChange(g, input, tonal, colours::tonal);
        fillChange(g, tonal, output, colours::bandwidth);

        juce::Path line;
        line.startNewSubPath(output.front());
        for (std::size_t i = 1; i < output.size(); ++i) line.lineTo(output[i]);
        g.setColour(colours::trace);
        g.strokePath(line, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

    dsp::HistoryQueue& history;
    Queue::Frame latest;
    int idle = 0;
    bool hasFrame = false;
};
}
