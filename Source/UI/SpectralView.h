#pragma once

#include "DisplayFrame.h"
#include "../DSP/HistoryQueue.h"

namespace loudness::ui
{
class SpectralView final : public DisplayFrame, private juce::Timer
{
public:
    SpectralView(const Fonts& fonts, dsp::HistoryQueue& historyToUse)
        : history(historyToUse), labelFont(fonts.make(15.0f, Fonts::Style::numeric))
    {
        auto& queue = history.spectrum();
        dsp::SpectrumQueue::Frame stale;
        for (unsigned i = 0; i < dsp::SpectrumQueue::capacity && queue.pop(stale); ++i) {}
        queue.setListening(true);
        refreshRenderingMode();
    }

    ~SpectralView() override
    {
        stopTimer();
        history.spectrum().setListening(false);
    }

    void refreshRenderingMode()
    {
        DisplayFrame::resized();
        const int rate = UiPreferences::simpleGui() ? 30 : dsp::SpectrumFrame::framesPerSecond;
        history.spectrum().setFrameRate(static_cast<unsigned>(rate));
        if (!frozen) startTimerHz(rate);
        repaint();
    }

    void setFrozen(bool next)
    {
        if (frozen == next) return;
        frozen = next;
        auto& queue = history.spectrum();
        if (frozen)
        {
            stopTimer();
            queue.setListening(false);
        }
        else
        {
            dsp::SpectrumFrame stale;
            for (unsigned i = 0; i < dsp::SpectrumQueue::capacity && queue.pop(stale); ++i) {}
            queue.setListening(true);
            refreshRenderingMode();
        }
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
        paintEdgeLabels(g, labelFont, clip, highLabel, lowLabel, true);
    }

private:
    using Queue = dsp::SpectrumQueue;
    using Frame = Queue::Frame;
    using Curve = std::array<juce::Point<float>, Frame::bands>;

    void timerCallback() override
    {
        const auto rate = history.getSampleRate();
        if (rate != labelRate)
        {
            labelRate = rate;
            const double nyquist = rate * 0.5;
            const auto khz = juce::String(nyquist / 1000.0, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
            highLabel = khz + " kHz";
            // The bottom band is the low-pass remainder of the octave tree.
            lowLabel = juce::String(juce::roundToInt(nyquist / (1 << (Frame::bands-1)))) + " Hz";
            repaint();
        }
        const auto stream = history.currentStream();
        Queue::Frame frame, newest;
        bool received = false;
        // Bound the amount of work even if the host is rendering offline.
        for (unsigned i = 0; i < Queue::capacity && history.spectrum().pop(frame); ++i)
            if (frame.stream == stream)
            {
                newest = frame;
                received = true;
            }
        if (received)
        {
            if (!hasFrame || latest.power != newest.power) repaint();
            latest = newest;
            idle = 0;
            hasFrame = true;
        }
        else if (hasFrame && (latest.stream != stream || ++idle >= 6))
        {
            hasFrame = false;
            repaint();
        }
    }

    static Curve makeCurve(const Frame::Powers& power, juce::Rectangle<float> plot)
    {
        Curve curve;
        for (int i = 0; i < Frame::bands; ++i)
        {
            constexpr float floorDb = -72.0f, ceilingDb = 3.0f;
            const float level = 10.0f * std::log10(std::max(1.0e-8f, power[i]));
            const float fraction = juce::jlimit(0.0f, 1.0f, (level-floorDb)/(ceilingDb-floorDb));
            curve[i] = { plot.getX() + fraction * plot.getWidth(),
                         plot.getY() + plot.getHeight() * i / (Frame::bands-1) };
        }
        return curve;
    }

    void paintSpectrum(juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        if (plot.isEmpty()) return;
        const auto input = makeCurve(latest.power[Frame::input], plot);
        const auto tonal = makeCurve(latest.power[Frame::tonal], plot);
        const auto output = makeCurve(latest.power[Frame::output], plot);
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
    juce::Font labelFont;
    juce::String highLabel, lowLabel;
    unsigned labelRate = 0;
    Queue::Frame latest;
    int idle = 0;
    bool hasFrame = false, frozen = false;
};
}
