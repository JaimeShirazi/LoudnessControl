#pragma once

#include "DisplayFrame.h"
#include "../DSP/HistoryQueue.h"

namespace loudness::ui
{
class ImagingView final : public DisplayFrame, private juce::Timer
{
public:
    ImagingView(const Fonts& fonts, dsp::HistoryQueue& historyToUse)
        : history(historyToUse), labelFont(fonts.make(15.0f))
    {
        auto& queue = history.imaging();
        dsp::ImagingFrame stale;
        for (unsigned i = 0; i < dsp::ImagingQueue::capacity && queue.pop(stale); ++i) {}
        queue.setListening(true);
        refreshRenderingMode();
    }

    ~ImagingView() override
    {
        stopTimer();
        history.imaging().setListening(false);
    }

    void refreshRenderingMode()
    {
        DisplayFrame::resized();
        const int rate = UiPreferences::simpleGui() ? 30 : dsp::ImagingFrame::framesPerSecond;
        history.imaging().setFrameRate(static_cast<unsigned>(rate));
        if (!frozen) startTimerHz(rate);
        repaint();
    }

    void setFrozen(bool next)
    {
        if (frozen == next) return;
        frozen = next;
        auto& queue = history.imaging();
        if (frozen)
        {
            stopTimer();
            queue.setListening(false);
        }
        else
        {
            dsp::ImagingFrame stale;
            for (unsigned i = 0; i < dsp::ImagingQueue::capacity && queue.pop(stale); ++i) {}
            queue.setListening(true);
            refreshRenderingMode();
        }
    }

    void paint(juce::Graphics& g) override
    {
        if (getLocalBounds().toFloat().reduced(0.5f).isEmpty()) return;
        const auto clip = paintDisplayBackground(g);
        {
            juce::Graphics::ScopedSaveState save(g);
            if (g.reduceClipRegion(clip))
                paintProfile(g, clip.getBounds().reduced(1.0f));
        }
        paintDisplayLighting(g);
        paintEdgeLabels(g, labelFont, clip, tr(text::right), tr(text::left), false);
    }

private:
    static constexpr int points = 17;
    using Profile = std::array<double, points>;
    using Curve = std::array<juce::Point<float>, points>;

    static void spread(Profile& profile, double power, double position, double radius)
    {
        if (power <= 0.0) return;
        Profile kernel {};
        double sum = 0.0;
        for (int i = 0; i < points; ++i)
        {
            const double coordinate = 1.0 - 2.0*i/(points-1);
            const double shape = std::max(0.0, 1.0-std::abs(coordinate-position)/radius);
            kernel[i] = shape*shape*(3.0-2.0*shape);
            sum += kernel[i];
        }
        const double scale = power / sum;
        for (int i = 0; i < points; ++i) profile[i] += scale*kernel[i];
    }

    static Profile fromSlices(const std::array<dsp::ImagingFrame::Energy, dsp::ImagingFrame::slices>& slices)
    {
        Profile result {};
        for (const auto& e : slices)
        {
            const double total = e.left + e.right;
            if (total <= 1.0e-14) continue;
            const double l = std::sqrt(e.left), r = std::sqrt(e.right);
            const double pan = (r-l)/(r+l);
            // In-phase correlated energy supports a narrow phantom image.
            // Diffuse and anticorrelated energy is shown toward the edges.
            const double coherent = l*r > 1.0e-8*total ? std::clamp(e.cross/(l*r), 0.0, 1.0) : 1.0;
            spread(result, coherent*total, pan, 0.28);
            spread(result, (1.0-coherent)*e.right, 0.82, 0.68);
            spread(result, (1.0-coherent)*e.left, -0.82, 0.68);
        }
        return result;
    }

    void timerCallback() override
    {
        const auto stream = history.currentStream();
        auto& queue = history.imaging();
        bool changed = false;
        if (activeStream != stream)
        {
            activeStream = stream;
            before = after = {};
            idle = 6;
            changed = true;
        }
        dsp::ImagingFrame frame;
        bool received = false;
        for (unsigned i = 0; i < dsp::ImagingQueue::capacity && queue.pop(frame); ++i)
        {
            if (frame.stream != activeStream) continue;
            const auto dry = fromSlices(frame.before);
            const auto wet = frame.before == frame.after ? dry : fromSlices(frame.after);
            const double follow = idle >= 6 ? 1.0 : 0.46;
            for (int j = 0; j < points; ++j)
            {
                const double nextBefore = before[j] + follow*(dry[j]-before[j]);
                const double nextAfter = after[j] + follow*(wet[j]-after[j]);
                changed |= before[j] != nextBefore || after[j] != nextAfter;
                before[j] = nextBefore;
                after[j] = nextAfter;
            }
            received = true;
            idle = 0;
        }
        if (!received && idle < 6 && ++idle == 6)
        {
            before = after = {};
            changed = true;
        }
        if (changed) repaint();
    }

    void paintProfile(juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        if (plot.isEmpty()) return;
        const float origin = plot.getRight();
        g.setColour(colours::trace.withAlpha(0.32f));
        g.drawVerticalLine(juce::roundToInt(origin), plot.getY(), plot.getBottom());
        g.drawHorizontalLine(juce::roundToInt(plot.getCentreY()), origin-5.0f, origin);

        double peak = 0.0, energy = 0.0;
        for (int i = 0; i < points; ++i)
        {
            peak = std::max({ peak, before[i], after[i] });
            energy += std::max(before[i], after[i]);
        }
        if (peak <= 1.0e-14) return;
        const double level = 10.0*std::log10(energy / dsp::ImagingFrame::slices);
        const double extent = plot.getWidth()*std::clamp((level + 68.0)/46.0, 0.0, 1.0);
        const auto curve = [&](const Profile& profile)
        {
            Curve result;
            for (int i = 0; i < points; ++i)
                result[i] = { origin - static_cast<float>(extent*std::sqrt(profile[i]/peak)),
                              plot.getY() + plot.getHeight()*i/(points-1) };
            return result;
        };
        const auto input = curve(before), output = curve(after);
        fillChange(g, input, output, colours::spatial);
        juce::Path line;
        line.startNewSubPath(output.front());
        for (std::size_t i = 1; i < output.size(); ++i) line.lineTo(output[i]);
        g.setColour(colours::trace);
        g.strokePath(line, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

    dsp::HistoryQueue& history;
    juce::Font labelFont;
    Profile before {}, after {};
    std::uint32_t activeStream = 0;
    int idle = 6;
    bool frozen = false;
};
}
