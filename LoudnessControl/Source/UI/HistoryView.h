#pragma once

#include "UiCommon.h"
#include "HistoryData.h"
#include "../Parameters.h"
#include <atomic>
#include <cmath>
#include <deque>
#include <vector>

namespace loudness::ui
{
class HistoryView : public juce::Component, private juce::Timer
{
public:
    explicit HistoryView(const Fonts& fontsToUse, juce::AudioProcessorValueTreeState& state,
                         dsp::HistoryQueue& historyQueue)
        : fonts(fontsToUse), queue(historyQueue),
          target(state.getRawParameterValue(parameters::spec(parameters::DialId::target).id))
    {
        jassert(target);
        queue.discardPending();
        stream = queue.currentStream();
        refreshGuides();
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(fonts.make(14.0f), exclusionLabel, 0.0f, 0.0f);
        exclusionLabelWidth = glyphs.getBoundingBox(0, -1, true).getWidth();
        // Dragging an adjacent control should not rebuild an unchanged plot.
        setBufferedToImage(true);
        startTimerHz(refreshRate);
    }

    ~HistoryView() override { stopTimer(); }

    void paint(juce::Graphics& g) override
    {
       #if LOUDNESS_PROFILE
        dsp::profile::GuiScope capture { queue.timings, {} };
        capture.sample.paint = true;
       #endif
        if (rangeDirty)
        {
            // The first paint after an editor becomes visible can precede its timer.
            refreshRange();
            scale.advance(visibleRange, 1.0 / refreshRate);
        }
        auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(colours::plot);
        g.fillRoundedRectangle(bounds, 16.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(bounds, 16.0f, 1.0f);
        auto plot = bounds.reduced(8.0f);
        auto axis = plot.removeFromRight(40.0f);
        const auto caption = plot.removeFromTop(16.0f);
        if (plot.isEmpty()) return;
        g.setFont(fonts.make(15.0f));
        g.setColour(colours::text.withAlpha(0.80f));
        g.drawText("LUFS", axis.withHeight(16.0f).toNearestInt(), juce::Justification::centredRight, false);
        if (visibleRange.reduction > 0.0f)
        {
            g.setColour(colours::limiter);
            g.drawText("Limiter  0 dB", caption.toNearestInt(), juce::Justification::centredLeft, false);
        }
        const float pixelsPerLu = plot.getHeight() / (scale.high - scale.low);
        const auto yForLUFS = [&](float value) { return plot.getY() + (scale.high - value) * pixelsPerLu; };
        tick = scale.tickStep(plot.getHeight(), tick);
        for (int level = tick * static_cast<int>(std::ceil(scale.low / tick)); level <= scale.high; level += tick)
        {
            const auto y = yForLUFS(static_cast<float>(level));
            g.setColour(colours::border.withAlpha(0.60f));
            g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight() + 3.0f);
            if (y + 7.0f > axis.getBottom() || y - 7.0f < caption.getBottom()) continue;
            g.setColour(colours::text.withAlpha(0.85f));
            g.drawText(juce::String(level), axis.withY(y - 8.0f).withHeight(16.0f).toNearestInt(),
                       juce::Justification::centredRight, false);
        }

        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(plot.toNearestInt());
        g.setColour(colours::border.withAlpha(0.45f));
        for (int i = 1; i < 8; ++i)
        {
            const auto x = plot.getX() + plot.getWidth() * i / 8.0f;
            g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        }
        const auto targetY = yForLUFS(controls.target);
        const auto xForTime = [&plot, this](double time)
        {
            return plot.getRight() - plot.getWidth() * static_cast<float>((clock.time - time) / history::windowSeconds);
        };

        // Exclusion is a time interval reported by the DSP, not a loudness boundary.
        // Merge consecutive excluded intervals before painting or measuring labels.
        excludedRegions.clear();
        rawDots.clear();
        limiterLine.clear();
        for (auto* band : { &rawArea, &pregainArea, &upwardArea, &downwardArea }) band->path.clear();
        for (auto* trace : { &pregainLine, &upwardLine, &downwardLine }) trace->clear();
        bool wasLimiting = false;
        float lastX = 0.0f, lastY = 0.0f;
        history::visibleSegments(samples, clock.time, [&](const auto& a, const auto& b, float reduction)
        {
            const float left = xForTime(a.time), right = xForTime(b.time);
            if (a.excludedFromWindow && right > left)
            {
                if (!excludedRegions.empty() && excludedRegions.back().getRight() >= left - 0.001f)
                    excludedRegions.back().setRight(right);
                else
                    excludedRegions.emplace_back(left, plot.getY(), right - left, plot.getHeight());
            }

            history::dotColumns(plot.getX(), left, right, yForLUFS(a.input), yForLUFS(b.input),
                [&](float x, float y)
                {
                    if (y >= plot.getY() - 1.0f && y <= plot.getBottom() + 1.0f)
                        rawDots.addEllipse(x - 1.1f, y - 1.1f, 2.2f, 2.2f);
                });

            // A frame reports maximum attenuation over the preceding interval.
            // Keep even a one-frame catch visible and break the line across missing data.
            const float zero = plot.getY() + 1.0f;
            const float y = zero + reduction * pixelsPerLu;
            const bool adjacent = wasLimiting && lastX == left;
            if (reduction > 0.0f)
            {
                limiterLine.add({ left, adjacent ? lastY : zero }, { left, y });
                limiterLine.add({ left, y }, { right, y });
            }
            else if (adjacent)
                limiterLine.add({ left, lastY }, { left, zero });
            wasLimiting = reduction > 0.0f;
            lastX = right;
            lastY = y;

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
                (hasPregain ? pregainArea : rawArea).add(x0, x1, base0, base1, bottom, bottom);

                if (hasPregain)
                    pregainLine.add({ x0, p0 }, { x1, p1 });
                if (down)
                {
                    downwardArea.add(x0, x1, p0, p1, o0, o1);
                    downwardLine.add({ x0, o0 }, { x1, o1 });
                }
                else if (up)
                {
                    upwardArea.add(x0, x1, o0, o1, p0, p1);
                    upwardLine.add({ x0, o0 }, { x1, o1 });
                }
            });
        });

        g.setColour(colours::silence.withAlpha(0.12f));
        for (const auto& region : excludedRegions) g.fillRect(region);

        rawArea.finish();
        fill(g, rawArea.path, rawColour());
        pregainArea.finish();
        fill(g, pregainArea.path, colours::pregain);
        upwardArea.finish();
        fill(g, upwardArea.path, colours::upward);
        downwardArea.finish();
        fill(g, downwardArea.path, colours::downward);

        g.setColour(rawColour());
        g.fillPath(rawDots);
        stroke(g, pregainLine.path, colours::pregain);
        stroke(g, upwardLine.path, colours::upward);
        stroke(g, downwardLine.path, colours::downward);

        g.setColour(colours::target);
        g.drawLine(plot.getX(), targetY, plot.getRight(), targetY, 1.5f);
        stroke(g, limiterLine.path, colours::limiter);
        g.setFont(fonts.make(14.0f));
        g.setColour(colours::silence);
        for (const auto& region : excludedRegions)
        {
            // Never shrink, wrap or truncate the label to fit a narrow region.
            if (region.getWidth() >= exclusionLabelWidth + 16.0f && region.getHeight() >= 30.0f)
                g.drawText(exclusionLabel, region.reduced(8.0f, 4.0f).withHeight(22.0f).toNearestInt(),
                           juce::Justification::centred, false);
        }
        if (samples.empty())
        {
            g.setColour(colours::text.withAlpha(0.65f));
            g.drawFittedText("Waiting for loudness measurements",
                plot.withHeight(26.0f).toNearestInt(), juce::Justification::centredLeft, 1);
        }
    }

private:
    static constexpr int refreshRate = 60;
    static constexpr float fillOpacity = 0.24f;

    struct Trace
    {
        juce::Path path;
        juce::Point<float> end;
        bool started = false;

        void clear() { path.clear(); started = false; }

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

    // Join adjacent trapezoids into a single strip. Preserve discontinuities,
    // correction crossings, and the original geometry; avoid one closed
    // subpath (and its rasterisation edges) per measurement interval.
    struct Band
    {
        juce::Path path;
        std::vector<juce::Point<float>> bottom;
        juce::Point<float> topEnd;

        void add(float x0, float x1, float top0, float top1, float bottom0, float bottom1)
        {
            if (x1 <= x0 || (top0 == bottom0 && top1 == bottom1)) return;
            const juce::Point<float> a { x0, top0 }, b { x1, top1 };
            const juce::Point<float> c { x0, bottom0 }, d { x1, bottom1 };
            if (bottom.empty() || topEnd != a || bottom.back() != c)
            {
                finish();
                path.startNewSubPath(a.x, a.y);
                bottom.push_back(c);
            }
            path.lineTo(b.x, b.y);
            bottom.push_back(d);
            topEnd = b;
        }

        void finish()
        {
            if (bottom.empty()) return;
            for (auto i = bottom.rbegin(); i != bottom.rend(); ++i)
                path.lineTo(i->x, i->y);
            path.closeSubPath();
            bottom.clear();
        }
    };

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

    // Message-thread only. The audio thread publishes through HistoryQueue.
    void appendSample(history::Sample sample)
    {
        if (!std::isfinite(sample.time) || !std::isfinite(sample.input)
            || !std::isfinite(sample.adjusted) || !std::isfinite(sample.output)
            || !std::isfinite(sample.limiterReductionDb)) return;
        if (!samples.empty() && sample.time <= samples.back().time) return;
        samples.push_back(sample);
        const auto oldest = sample.time - history::windowSeconds - 2.0 * history::maximumGap;
        // Retain one preceding frame so the path can intersect the left edge.
        while (samples.size() > 1 && samples[1].time <= oldest)
            samples.pop_front();
    }

    void refreshRange()
    {
        rangeDirty = false;
        visibleRange = history::LevelRange(controls.target);
        history::visibleSegments(samples, clock.time, [&](const auto& a, const auto& b, float reduction)
        {
            visibleRange.include(a);
            visibleRange.include(b);
            visibleRange.reduction = std::max(visibleRange.reduction, reduction);
        });
    }

    void refreshGuides() noexcept
    {
        controls.target = target->load(std::memory_order_relaxed);
    }

    void updateStream(std::uint32_t nextStream)
    {
        if (nextStream == stream) return;
        samples.clear();
        clock = {};
        scale = {};
        tick = 0;
        rangeDirty = true;
        stream = nextStream;
    }

    void timerCallback() override
    {
        const auto oldTime = clock.time;
        const double wall = juce::Time::getMillisecondCounterHiRes() * 0.001;
       #if LOUDNESS_PROFILE
        dsp::profile::GuiScope capture { queue.timings, {} };
        capture.sample.timerIntervalMs = lastTick == 0.0 ? 0.0 : 1000.0 * (wall - lastTick);
       #endif
        const double dt = std::clamp(wall - lastTick, 0.0, 0.10);
        lastTick = wall;
        const auto oldSize = samples.size();
        const auto oldStream = stream;
        const auto oldTarget = controls.target;
        refreshGuides();
        updateStream(queue.currentStream());
        dsp::HistoryQueue::Frame frame {};
        // Bound work per tick even during faster-than-real-time rendering.
        for (std::uint32_t i = 0; i < dsp::HistoryQueue::capacity && queue.tryPop(frame); ++i)
        {
            updateStream(queue.currentStream());
           #if LOUDNESS_PROFILE
            ++capture.sample.drained;
           #endif
            if (frame.stream == stream)
                appendSample(frame.sample);
        }
        updateStream(queue.currentStream());
        if (!samples.empty()) clock.advance(wall, samples.back().time);
        const bool dataChanged = clock.time != oldTime || samples.size() != oldSize
                              || stream != oldStream || controls.target != oldTarget;
        rangeDirty = rangeDirty || dataChanged;
        if (!isShowing()) return;
        const bool rangeNeededRefresh = rangeDirty;
        if (rangeDirty) refreshRange();
        const bool scaleChanged = scale.advance(visibleRange, dt);
        if (rangeNeededRefresh || scaleChanged)
            repaint();
    }

    const juce::String exclusionLabel { "Excluded from sample window" };
    float exclusionLabelWidth = 0.0f;
    const Fonts& fonts;
    dsp::HistoryQueue& queue;
    const std::atomic<float>* target;
    struct Guides
    {
        float target = 0.0f;
    } controls;
    std::deque<history::Sample> samples;
    history::PresentationClock clock;
    history::Scale scale;
    double lastTick = 0.0;
    history::LevelRange visibleRange { -14.0f };
    bool rangeDirty = true;
    int tick = 0;
    std::vector<juce::Rectangle<float>> excludedRegions;
    Band rawArea, pregainArea, downwardArea, upwardArea;
    Trace pregainLine, downwardLine, upwardLine, limiterLine;
    juce::Path rawDots;
    std::uint32_t stream = 0;
};
}
