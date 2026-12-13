#pragma once

#include "DisplayFrame.h"
#include "HistoryData.h"
#include "../Parameters.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace loudness::ui
{
class HistoryView : public DisplayFrame, private juce::Timer
{
public:
    explicit HistoryView(const Fonts& fontsToUse, juce::AudioProcessorValueTreeState& state,
                         dsp::HistoryQueue& historyQueue)
        : fonts(fontsToUse), queue(historyQueue),
          target(state.getRawParameterValue(parameters::spec(parameters::DialId::target).id))
    {
        jassert(target);
        queue.discardPending();
        timeline.target = target->load(std::memory_order_relaxed);
        // Dragging an adjacent control should not rebuild an unchanged plot.
        refreshImageBuffering();
        startTimerHz(idleRate);
    }

    void setHistoryDuration(double seconds)
    {
        if (timeline.duration() == seconds) return;
        timeline.setDuration(seconds);
        repaint();
    }

    void refreshRenderingMode()
    {
        DisplayFrame::resized();
        refreshImageBuffering();
        if (!frozen) startTimerHz(timerRate());
        repaint();
    }

    void refreshImageBuffering() { setBufferedToImage(!useFlatRendering(*this)); }

    void setFrozen(bool next)
    {
        if (frozen == next) return;
        frozen = next;
        if (frozen)
        {
            if (learning) startTimerHz(idleRate);
            else stopTimer();
        }
        else
        {
            queue.discardPending();
            refreshRenderingMode();
        }
    }

    void setPregainLearning(bool enabled)
    {
        if (learning == enabled) return;
        learning = enabled;
        if (enabled) learningStarted = juce::Time::getMillisecondCounterHiRes();
        if (frozen)
        {
            if (learning) startTimerHz(idleRate);
            else stopTimer();
        }
        repaint();
    }

    void setGainLaneHeight(int logicalHeight)
    {
        if (logicalHeight == laneHeight) return;
        laneHeight = logicalHeight;
        repaint();
    }

    ~HistoryView() override { stopTimer(); }

    void paint(juce::Graphics& g) override
    {
       #if LOUDNESS_PROFILE
        dsp::profile::GuiScope capture { queue.timings, {} };
        capture.sample.paint = true;
       #endif
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (bounds.isEmpty()) return;
        const auto screenClip = paintDisplayBackground(g);
        const auto screen = screenClip.getBounds();
        const bool simple = UiPreferences::simpleGui();
        juce::Path laneClip;
        const auto zones = regions(screen);
        const auto laneRadius = [](juce::Rectangle<float> lane)
        {
            return juce::jmin(14.0f, 0.5f*juce::jmin(lane.getWidth(), lane.getHeight()));
        };
        if (simple)
        {
            // Keep the original outer profile and reveal the frame between the
            // three rounded screen interiors.
            g.setColour(colours::display(colours::panel));
            g.fillPath(screenClip);
            for (const auto lane : { zones.cut, zones.programme, zones.lift })
                if (!lane.isEmpty()) laneClip.addRoundedRectangle(lane, laneRadius(lane));
            g.setColour(colours::display(colours::plot));
            g.fillPath(laneClip);
        }
        const auto& clip = simple ? laneClip : screenClip;
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(clip))
                paintPlot(g, screen);
        }
        // The frame casts a shadow over the graph, not just its background.
        paintDisplayLighting(g, !simple);
        // Labels float above the recessed display and its inset shading.
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(clip))
                paintPlotLabels(g, screen);
        }
        if (learning || timeline.display == history::Display::waiting)
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(learning ? screenClip : clip))
                paintStatus(g, screen);
        }
        if (simple)
        {
            g.setColour(colours::display(colours::border));
            for (const auto lane : { zones.cut, zones.programme, zones.lift })
                if (!lane.isEmpty()) g.drawRoundedRectangle(lane, laneRadius(lane), 1.0f);
        }
    }

private:
    struct Regions { juce::Rectangle<float> cut, programme, lift; };
    Regions regions(juce::Rectangle<float> screen) const
    {
        const auto [height, gap] = history::LaneLayout::fit(screen.getHeight(), static_cast<float>(laneHeight));
        auto cut = screen.removeFromTop(height);
        auto lift = screen.removeFromBottom(height);
        return { cut, screen.reduced(0.0f, gap), lift };
    }

    // The inset and drawable depth are fixed for every point on this axis during a paint.
    static auto gainAxis(juce::Rectangle<float> lane, const history::GainScale& scale, bool cut)
    {
        const float inset = UiPreferences::simpleGui() ? std::min(13.0f, lane.getHeight()*0.5f)
                                                       : std::min(9.0f, lane.getHeight()*0.08f);
        const float span = lane.getHeight()-2.0f*inset;
        const float origin = cut ? lane.getY() : lane.getBottom();
        return [=, maximum = scale.maximum](float gain)
        {
            const float depth = inset + span*std::clamp(gain/maximum, 0.0f, 1.0f);
            return cut ? origin+depth : origin-depth;
        };
    }

    void paintPlot(juce::Graphics& g, juce::Rectangle<float> screen)
    {
        const auto zones = regions(screen);
        const auto plot = zones.programme;
        if (plot.getWidth() <= 0.0f || plot.getHeight() < 2.0f) return;
        const int columns = UiPreferences::simpleGui() ? 6 : 8;
        for (int i = 1; i < columns; ++i)
        {
            const float x = screen.getX() + screen.getWidth()*i/static_cast<float>(columns);
            drawGridLine(g, screen, x, false, 0.45f);
        }
        const auto cutY = gainAxis(zones.cut, timeline.cutScale, true);
        const auto liftY = gainAxis(zones.lift, timeline.liftScale, false);
        const auto minimumVisibleGain = [](const auto& axis, float maximum)
        {
            // Require enough gain to matter and enough separation to see it.
            const float span = std::abs(axis(maximum)-axis(0.0f));
            return std::max(0.15f, 1.5f*maximum/std::max(1.0f, span));
        };
        const float cutThreshold = minimumVisibleGain(cutY, timeline.cutScale.maximum);
        const float liftThreshold = minimumVisibleGain(liftY, timeline.liftScale.maximum);
        const auto gainGrid = [&](juce::Rectangle<float> lane, const history::GainScale& scale, const auto& y)
        {
            const int step = scale.tickStep(tickHeight(lane));
            for (int db = 0; db <= scale.maximum; db += step)
                drawGridLine(g, lane, y(static_cast<float>(db)), true, 0.6f);
        };
        gainGrid(zones.cut, timeline.cutScale, cutY);
        gainGrid(zones.lift, timeline.liftScale, liftY);
        const float pixelsPerLu = plot.getHeight() / (timeline.scale.high - timeline.scale.low);
        const auto yForLUFS = [&](float value) { return plot.getY() + (timeline.scale.high - value) * pixelsPerLu; };
        tick = timeline.scale.tickStep(tickHeight(plot), tick);
        for (int level = tick * static_cast<int>(std::ceil(timeline.scale.low / tick)); level <= timeline.scale.high; level += tick)
            drawGridLine(g, plot, yForLUFS(static_cast<float>(level)), true, 0.60f);

        const auto targetY = yForLUFS(timeline.target);
        const auto xForTime = [&plot, this](double time)
        {
            return plot.getRight() - plot.getWidth() * static_cast<float>((timeline.clock.time - time) / timeline.duration());
        };

        g.setColour(colours::display(colours::target));
        if (targetY >= plot.getY() && targetY <= plot.getBottom())
            g.drawLine(plot.getX(), targetY, plot.getRight(), targetY, 1.5f);

        for (auto* bands : { &upwardAreas, &downwardAreas, &limiterAreas, &tonalAreas, &bandwidthAreas })
            for (auto& band : *bands) band.path.clear();
        for (auto* trace : { &audibleLine, &upwardLine, &downwardLine, &limiterLine, &quietCutLine, &quietLiftLine,
                             &tonalCutLine, &tonalLiftLine, &bandwidthCutLine, &bandwidthLiftLine }) trace->clear();
        const float top = plot.getY() + 1.0f, bottom = plot.getBottom() - 1.0f;
        history::visibleSegments(timeline.samples, timeline.clock.time, timeline.duration(), [&](const auto& a, const auto& b, float reduction)
        {
            const float left = xForTime(a.time), right = xForTime(b.time);
            const int mode = b.deltaMonitoring ? 1 : 0;
            auto& upwardArea = upwardAreas[mode];
            auto& downwardArea = downwardAreas[mode];
            auto& limiterArea = limiterAreas[mode];
            if (!b.deltaMonitoring)
                audibleLine.add({ left, juce::jlimit(top, bottom, yForLUFS(a.output)) },
                            { right, juce::jlimit(top, bottom, yForLUFS(b.output)) });

            // Stack the limiter band against the compression band at the
            // pre-limit tap. Both loudness measurements use the same window.
            if (a.output < a.afterCompression || b.output < b.afterCompression)
                limiterArea.add(left, right, yForLUFS(a.afterCompression), yForLUFS(b.afterCompression),
                                yForLUFS(std::min(a.output, a.afterCompression)),
                                yForLUFS(std::min(b.output, b.afterCompression)));

            history::gainSegments(a, b, [&](const auto& first, const auto& last)
            {
                const auto e0 = history::edgeOffsets(first, reduction), e1 = history::edgeOffsets(last, reduction);
                const float x0 = xForTime(first.time), x1 = xForTime(last.time);
                const auto edge = [&](Trace& line, bool cut, float offset0, float offset1,
                                      float contribution0, float contribution1)
                {
                    const float threshold = cut ? cutThreshold : liftThreshold;
                    if (std::max(contribution0, contribution1) <= threshold) return;
                    const auto& y = cut ? cutY : liftY;
                    const auto pointAt = [&](float t)
                    {
                        if (t == 0.0f) return juce::Point<float> { x0, y(offset0) };
                        if (t == 1.0f) return juce::Point<float> { x1, y(offset1) };
                        return juce::Point<float> { x0 + t*(x1-x0), y(offset0 + t*(offset1-offset0)) };
                    };
                    const auto crossing = [&] { return (threshold-contribution0)/(contribution1-contribution0); };
                    const auto start = pointAt(contribution0 < threshold ? crossing() : 0.0f);
                    const auto end = pointAt(contribution1 < threshold ? crossing() : 1.0f);
                    if (line.started && line.end.x == start.x && line.end != start) line.add(line.end, start);
                    line.add(start, end);
                };
                edge(limiterLine, true, reduction, reduction, reduction, reduction);
                edge(downwardLine, true, e0.downward, e1.downward, e0.downward-reduction, e1.downward-reduction);
                edge(upwardLine, false, e0.upwardEdge(), e1.upwardEdge(), e0.upward, e1.upward);
                edge(quietCutLine, true, e0.cutTotal(), e1.cutTotal(), e0.silenceCut, e1.silenceCut);
                edge(quietLiftLine, false, e0.liftTotal(), e1.liftTotal(), e0.silenceLift, e1.silenceLift);
                edge(tonalCutLine, true, e0.tonalCutEdge(), e1.tonalCutEdge(), -e0.tonal, -e1.tonal);
                edge(tonalLiftLine, false, e0.tonalLiftEdge(), e1.tonalLiftEdge(), e0.tonal, e1.tonal);
                edge(bandwidthCutLine, true, e0.bandwidthCutEdge(), e1.bandwidthCutEdge(), -e0.bandwidth, -e1.bandwidth);
                edge(bandwidthLiftLine, false, e0.bandwidthLiftEdge(), e1.bandwidthLiftEdge(), e0.bandwidth, e1.bandwidth);

                const auto stageBand = [&](Band& band, float a0, float a1, float b0, float b1)
                {
                    band.add(x0, x1, yForLUFS(std::max(a0, b0)), yForLUFS(std::max(a1, b1)),
                             yForLUFS(std::min(a0, b0)), yForLUFS(std::min(a1, b1)));
                };
                const float compression = (first.afterCompression-first.beforeCompression)
                                        + (last.afterCompression-last.beforeCompression);
                if (compression*(e0.tonal+e1.tonal) < 0.0f)
                    stageBand(tonalAreas[mode], first.output, last.output,
                              first.output-e0.tonal, last.output-e1.tonal);
                else
                    stageBand(tonalAreas[mode], first.beforeTonal, last.beforeTonal, first.afterTonal, last.afterTonal);
                stageBand(bandwidthAreas[mode], first.afterTonal, last.afterTonal,
                          first.beforeCompression, last.beforeCompression);
            });

            history::splitAtCorrectionCrossing(a, b, [&](const auto& first, const auto& last)
            {
                const float x0 = xForTime(first.time), x1 = xForTime(last.time);
                const float p0 = yForLUFS(first.beforeCompression), p1 = yForLUFS(last.beforeCompression);
                const float o0 = yForLUFS(first.afterCompression), o1 = yForLUFS(last.afterCompression);
                if (first.afterCompression > first.beforeCompression || last.afterCompression > last.beforeCompression)
                    upwardArea.add(x0, x1, o0, o1, p0, p1);
                else if (first.afterCompression < first.beforeCompression || last.afterCompression < last.beforeCompression)
                    downwardArea.add(x0, x1, p0, p1, o0, o1);
            });
        });

        {
            juce::Graphics::ScopedSaveState save(g);
            clipTo(g, plot);
            for (int mode = 0; mode < 2; ++mode)
            {
                const float opacity = mode == 1 ? 1.0f : fillOpacity;
                tonalAreas[mode].finish();
                bandwidthAreas[mode].finish();
                upwardAreas[mode].finish();
                downwardAreas[mode].finish();
                limiterAreas[mode].finish();
                fill(g, tonalAreas[mode].path, colours::tonal, opacity);
                fill(g, bandwidthAreas[mode].path, colours::bandwidth, opacity);
                fill(g, upwardAreas[mode].path, colours::upward, opacity);
                fill(g, downwardAreas[mode].path, colours::downward, opacity);
                fill(g, limiterAreas[mode].path, colours::limiter, opacity);
            }
        }
        stroke(g, upwardLine.path, colours::upward);
        stroke(g, downwardLine.path, colours::downward);
        stroke(g, limiterLine.path, colours::limiter);
        stroke(g, quietCutLine.path, colours::silence);
        stroke(g, quietLiftLine.path, colours::silence);
        stroke(g, tonalCutLine.path, colours::tonal);
        stroke(g, tonalLiftLine.path, colours::tonal);
        stroke(g, bandwidthCutLine.path, colours::bandwidth);
        stroke(g, bandwidthLiftLine.path, colours::bandwidth);
        if (audibleLine.started)
        {
            g.setColour(colours::trace);
            g.strokePath(audibleLine.path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                                               juce::PathStrokeType::rounded));
        }
    }

    static void clipTo(juce::Graphics& g, juce::Rectangle<float> box)
    {
        juce::Path clip;
        clip.addRectangle(box);
        g.reduceClipRegion(clip);
    }

    void paintPlotLabels(juce::Graphics& g, juce::Rectangle<float> interior)
    {
        const auto zones = regions(interior);
        const bool simple = UiPreferences::simpleGui();
        const auto font = fonts.make(simple ? 22.5f : 15.0f, Fonts::Style::numeric);
        const float labelHeight = simple ? 24.0f : 16.0f;
        const float halfLabel = labelHeight * 0.5f;
        const auto labels = [&](juce::Rectangle<float> lane, const history::GainScale& scale, bool cut)
        {
            juce::Graphics::ScopedSaveState save(g);
            clipTo(g, lane);
            const auto area = lane.reduced(labelPadding, 0.0f);
            auto axis = area.withTrimmedLeft(std::max(0.0f, area.getWidth()-(simple ? 70.0f : 54.0f)));
            paintLabelBackdrop(g, lane, axis);
            const int step = scale.tickStep(tickHeight(lane));
            const auto yForGain = gainAxis(lane, scale, cut);
            for (int db = 0; db <= scale.maximum; db += step)
            {
                const float y = yForGain(static_cast<float>(db));
                drawShadowedAxisLabel(g, font, juce::String(cut ? "-" : "+") + juce::String(db),
                                      axis.withHeight(labelHeight).withY(y-halfLabel),
                                      colours::display(cut ? colours::downward : colours::upward).interpolatedWith(colours::text, 0.38f));
            }
        };
        labels(zones.cut, timeline.cutScale, true);
        labels(zones.lift, timeline.liftScale, false);
        const auto screen = zones.programme;
        juce::Graphics::ScopedSaveState save(g);
        clipTo(g, screen);
        auto labelArea = screen.reduced(labelPadding);
        if (labelArea.isEmpty()) return;
        const auto axis = labelArea.removeFromRight(juce::jmin(simple ? 62.0f : 40.0f, labelArea.getWidth()));
        paintLabelBackdrop(g, screen, axis);
        drawShadowedAxisLabel(g, font, "LUFS", axis.withHeight(labelHeight),
                              colours::text.withAlpha(0.80f));

        const float pixelsPerLu = screen.getHeight() / (timeline.scale.high - timeline.scale.low);
        if (tick > 0)
        {
            for (int level = tick * static_cast<int>(std::ceil(timeline.scale.low / tick)); level <= timeline.scale.high; level += tick)
            {
                const auto y = screen.getY() + (timeline.scale.high - static_cast<float>(level)) * pixelsPerLu;
                // Leave room for the LUFS caption and keep tick labels away from the rounded corners.
                if (y + halfLabel > axis.getBottom() || y - halfLabel < axis.getY() + labelHeight + 4.0f) continue;
                drawShadowedAxisLabel(g, font, juce::String(level), axis.withY(y - halfLabel).withHeight(labelHeight),
                                      colours::text.withAlpha(0.85f));
            }
        }
    }

    void paintStatus(juce::Graphics& g, juce::Rectangle<float> screen) const
    {
        const float height = std::clamp(screen.getWidth()*0.085f, 24.0f, 36.0f);
        const auto lettering = [&](const char* message, float size)
        {
            juce::GlyphArrangement glyphs;
            const auto area = screen.reduced(6.0f, 0.0f);
            glyphs.addFittedText(fonts.make(size), tr(message), area.getX(), area.getY(),
                                 area.getWidth(), area.getHeight(), juce::Justification::centred, 1);
            juce::Path path;
            glyphs.createPath(path);
            return path;
        };
        const auto draw = [&](juce::Path& path, float y, float opacity)
        {
            const auto offset = screen.getCentre().translated(0.0f, y) - path.getBounds().getCentre();
            path.applyTransform(juce::AffineTransform::translation(offset.x, offset.y));
            if (!useFlatRendering(*this))
                juce::DropShadow(juce::Colours::black.withAlpha(0.85f * opacity), 7, { 0, 3 }).drawForPath(g, path);
            g.setColour(colours::text.withAlpha(opacity));
            g.fillPath(path);
        };

        if (learning)
        {
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - learningStarted;
            const float opacity = static_cast<float>(0.75 + 0.25 * std::cos(elapsed * juce::MathConstants<double>::twoPi / 1400.0));
            std::array lines { lettering(text::learningPregain, height),
                               lettering(text::stopLearning, height * 0.55f),
                               lettering(text::learningVolumeWarning, height * 0.55f) };
            const float gap = height * 0.16f;
            float totalHeight = 2.0f * gap;
            for (const auto& line : lines) totalHeight += line.getBounds().getHeight();
            float top = -0.5f * totalHeight;
            for (auto& line : lines)
            {
                const float lineHeight = line.getBounds().getHeight();
                draw(line, top + 0.5f * lineHeight, opacity);
                top += lineHeight + gap;
            }
        }
        else
        {
            auto message = lettering(text::waitingInputOrPlayback, height);
            draw(message, 0.0f, 1.0f);
        }
    }

    static void paintLabelBackdrop(juce::Graphics& g, juce::Rectangle<float> lane,
                                   juce::Rectangle<float> axis)
    {
        if (!UiPreferences::simpleGui() || lane.isEmpty() || axis.isEmpty()) return;
        const auto strip = lane.withLeft(juce::jmax(lane.getX(), axis.getX()-12.0f));
        const auto dark = juce::Colours::black.withAlpha(0.47f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, strip.getTopLeft(),
                                               dark, strip.getTopRight(), false));
        g.fillRect(strip);
    }

    static float tickHeight(juce::Rectangle<float> lane)
    {
        return lane.getHeight() * (UiPreferences::simpleGui() ? 0.75f : 1.0f);
    }

    static constexpr float labelPadding = 8.0f;

    static constexpr int idleRate = 15;
    static constexpr float fillOpacity = 0.24f;

    int timerRate() const noexcept
    {
        if (!fastTimer) return idleRate;
        return UiPreferences::simpleGui() ? 30 : history::refreshRate;
    }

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

    static void fill(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float opacity)
    {
        g.setColour(colours::display(colour).withAlpha(opacity));
        g.fillPath(path);
    }

    static void stroke(juce::Graphics& g, const juce::Path& path, juce::Colour colour)
    {
        g.setColour(colours::display(colour));
        g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

    void timerCallback() override
    {
        if (frozen)
        {
            if (learning && isShowing()) repaint();
            return;
        }
       #if LOUDNESS_PROFILE
        dsp::profile::GuiScope capture { queue.timings, {} };
       #endif
        const auto wall = juce::Time::getMillisecondCounterHiRes()*0.001;
        const bool showing = isShowing();
        const auto result = timeline.advance(wall, target->load(std::memory_order_relaxed), queue, showing);
       #if LOUDNESS_PROFILE
        capture.sample.timerIntervalMs = 1000.0*result.interval;
        capture.sample.drained = result.drained;
       #endif
        const bool active = showing && timeline.display == history::Display::graph;
        if (active != fastTimer)
        {
            fastTimer = active;
            startTimerHz(timerRate());
        }
        if ((result.repaint || learning) && showing) repaint();
    }

    const Fonts& fonts;
    dsp::HistoryQueue& queue;
    const std::atomic<float>* target;
    history::Timeline timeline;
    bool fastTimer = false, frozen = false, learning = false;
    double learningStarted = 0.0;
    int tick = 0, laneHeight = 0;
    std::array<Band, 2> downwardAreas, upwardAreas, limiterAreas, tonalAreas, bandwidthAreas;
    Trace audibleLine, downwardLine, upwardLine, limiterLine, quietCutLine, quietLiftLine;
    Trace tonalCutLine, tonalLiftLine, bandwidthCutLine, bandwidthLiftLine;
};
}
