#pragma once

#include "UiCommon.h"
#include "HistoryData.h"
#include "../Parameters.h"
#include <atomic>
#include <deque>

namespace loudness::ui
{
// Temporary source: reads the real automation parameters, but generates fake LUFS.
// Replace this source with real measurement frames when the DSP is implemented.
class HistoryPreviewSource
{
public:
    explicit HistoryPreviewSource(juce::AudioProcessorValueTreeState& state)
        : target(state.getRawParameterValue(parameters::spec(parameters::DialId::target).id)),
          silence(state.getRawParameterValue(parameters::spec(parameters::DialId::silence).id)),
          pregain(state.getRawParameterValue(parameters::spec(parameters::DialId::pregain).id)),
          downward(state.getRawParameterValue(parameters::spec(parameters::DialId::downward).id)),
          upward(state.getRawParameterValue(parameters::spec(parameters::DialId::upward).id)),
          silenceEnabled(state.getRawParameterValue(parameters::spec(parameters::ToggleId::silenceEnabled).id))
    {
        jassert(target && silence && pregain && downward && upward && silenceEnabled);
    }

    history::Controls getControls() const noexcept
    {
        const auto t = target->load(std::memory_order_relaxed);
        return { t, parameters::effectiveSilence(silence->load(std::memory_order_relaxed), t),
                 pregain->load(std::memory_order_relaxed), downward->load(std::memory_order_relaxed),
                 upward->load(std::memory_order_relaxed), silenceEnabled->load(std::memory_order_relaxed) >= 0.5f };
    }

    static float inputAt(double elapsedSeconds) noexcept
    {
        // A sine wave in LUFS, not an audible sine wave. -58 to -2 LUFS.
        constexpr double period = 4.0;
        return -30.0f + 28.0f * static_cast<float>(std::sin(
            juce::MathConstants<double>::twoPi * elapsedSeconds / period));
    }

private:
    const std::atomic<float>* target;
    const std::atomic<float>* silence;
    const std::atomic<float>* pregain;
    const std::atomic<float>* downward;
    const std::atomic<float>* upward;
    const std::atomic<float>* silenceEnabled;
};

class HistoryView : public juce::Component, private juce::Timer
{
public:
    explicit HistoryView(const Fonts& fontsToUse, juce::AudioProcessorValueTreeState& state)
        : fonts(fontsToUse), preview(state), controls(preview.getControls())
    {
        startTimerHz(refreshRate);
    }

    ~HistoryView() override { stopTimer(); }

    void paint(juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(colours::plot);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
        auto plot = bounds.reduced(8.0f);
        if (plot.isEmpty()) return;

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

        const auto yForLUFS = [&plot](float value)
        {
            constexpr auto low = parameters::spec(parameters::DialId::silence).minimum;
            constexpr auto high = parameters::spec(parameters::DialId::target).maximum;
            // Do not clamp individual points: clip the finished paths at the plot instead.
            return plot.getY() + plot.getHeight() * (high - value) / (high - low);
        };
        const auto targetY = yForLUFS(controls.target);
        const auto silenceY = controls.silenceEnabled ? yForLUFS(controls.silence) : plot.getBottom();
        const auto xForTime = [&plot, this](double time)
        {
            return plot.getRight() - plot.getWidth() * static_cast<float>((displayTime - time) / historySeconds);
        };

        juce::Path rawArea, pregainArea, downwardArea, upwardArea;
        Trace rawLine, pregainLine, downwardLine, upwardLine;
        for (std::size_t i = 1; i < samples.size(); ++i)
        {
            const auto& a = samples[i - 1];
            const auto& b = samples[i];
            if (b.time - a.time > maximumSampleGap)
                continue; // Do not invent data across a suspended UI or stalled message thread.

            rawLine.add({ xForTime(a.time), yForLUFS(a.input) },
                        { xForTime(b.time), yForLUFS(b.input) });

            history::splitAtCorrectionCrossing(a, b, [&](const auto& first, const auto& last)
            {
                const float x0 = xForTime(first.time), x1 = xForTime(last.time);
                const float p0 = yForLUFS(first.adjusted), p1 = yForLUFS(last.adjusted);
                const float o0 = yForLUFS(first.output), o1 = yForLUFS(last.output);
                const bool hasPregain = first.input != first.adjusted || last.input != last.adjusted;
                const bool down = first.output < first.adjusted || last.output < last.adjusted;
                const bool up = first.output > first.adjusted || last.output > last.adjusted;

                // Base starts at the lower LOUDNESS (larger screen Y) of adjusted/output.
                // Downward compression therefore replaces, rather than overlays, the base fill.
                const float base0 = std::max(p0, o0), base1 = std::max(p1, o1);
                const float bottom = std::max({ plot.getBottom(), base0, base1 });
                addBand(hasPregain ? pregainArea : rawArea, x0, x1, base0, base1, bottom, bottom);

                if (hasPregain)
                    pregainLine.add({ x0, p0 }, { x1, p1 });
                if (down)
                {
                    addBand(downwardArea, x0, x1, p0, p1, o0, o1);
                    downwardLine.add({ x0, o0 }, { x1, o1 });
                }
                else if (up)
                {
                    addBand(upwardArea, x0, x1, o0, o1, p0, p1);
                    upwardLine.add({ x0, o0 }, { x1, o1 });
                }
            });
        }

        // Keep the exclusion region free of fills. Traces remain visible there,
        // including the capped upward correction, to make the behaviour testable.
        {
            juce::Graphics::ScopedSaveState clip(g);
            juce::Path fillClip;
            fillClip.addRectangle(plot.withBottom(silenceY));
            g.reduceClipRegion(fillClip);
            fill(g, rawArea, rawColour());
            fill(g, pregainArea, colours::pregain);
            fill(g, upwardArea, colours::upward);
            fill(g, downwardArea, colours::downward);
        }

        constexpr float dashes[] { 1.0f, 4.0f };
        juce::Path dotted;
        juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
            .createDashedStroke(dotted, rawLine.path, dashes, 2);
        g.setColour(rawColour());
        g.fillPath(dotted);
        stroke(g, pregainLine.path, colours::pregain);
        stroke(g, upwardLine.path, colours::upward);
        stroke(g, downwardLine.path, colours::downward);

        g.setColour(colours::target);
        g.drawLine(plot.getX(), targetY, plot.getRight(), targetY, 1.5f);
        g.setFont(fonts.make(14.0f));
        if (controls.silenceEnabled)
        {
            g.setColour(colours::silence);
            g.drawLine(plot.getX(), silenceY, plot.getRight(), silenceY, 1.5f);
            if (plot.getBottom() - silenceY >= 24.0f)
                g.drawFittedText("Excluded from sample window",
                    plot.withY(silenceY + 4.0f).withHeight(24.0f).toNearestInt(),
                    juce::Justification::centredLeft, 1);
        }
        g.setColour(colours::text.withAlpha(0.65f));
        g.drawFittedText("History preview (synthetic LUFS)",
            plot.withHeight(26.0f).toNearestInt(), juce::Justification::centredLeft, 1);
    }

private:
    static constexpr double historySeconds = 10.0;
    static constexpr int refreshRate = 60;
    static constexpr double maximumSampleGap = 0.25;
    static constexpr float fillOpacity = 0.24f;

    struct Trace
    {
        juce::Path path;
        juce::Point<float> end;
        bool started = false;

        void add(juce::Point<float> a, juce::Point<float> b)
        {
            if (!started || end != a)
                path.startNewSubPath(a.x, a.y);
            path.lineTo(b.x, b.y);
            end = b;
            started = true;
        }
    };

    static juce::Colour rawColour() { return juce::Colour(0xff9aa0a8); }

    static void addBand(juce::Path& path, float x0, float x1,
                        float top0, float top1, float bottom0, float bottom1)
    {
        if (x1 <= x0 || (top0 == bottom0 && top1 == bottom1)) return;
        path.startNewSubPath(x0, top0);
        path.lineTo(x1, top1);
        path.lineTo(x1, bottom1);
        path.lineTo(x0, bottom0);
        path.closeSubPath();
    }

    static void fill(juce::Graphics& g, const juce::Path& path, juce::Colour colour)
    {
        g.setColour(colour.withAlpha(fillOpacity));
        g.fillPath(path);
    }

    static void stroke(juce::Graphics& g, const juce::Path& path, juce::Colour colour)
    {
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

    // Message-thread entry point for captured frames. Real DSP will need a
    // thread-safe transport to here, rather than calling this from processBlock.
    void appendSample(history::Sample sample)
    {
        if (!samples.empty() && sample.time <= samples.back().time) return;
        samples.push_back(sample);
        displayTime = sample.time;
        const auto oldest = displayTime - historySeconds;
        // Retain one preceding frame so the path can intersect the left edge.
        while (samples.size() > 1 && samples[1].time <= oldest)
            samples.pop_front();
    }

    void timerCallback() override
    {
        if (!isShowing()) return;
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (!started)
        {
            startTime = now;
            started = true;
        }
        controls = preview.getControls();
        appendSample(history::evaluate(now, HistoryPreviewSource::inputAt(now - startTime), controls));
        repaint();
    }

    const Fonts& fonts;
    HistoryPreviewSource preview;
    history::Controls controls;
    std::deque<history::Sample> samples;
    double startTime = 0.0, displayTime = 0.0;
    bool started = false;
};
}
