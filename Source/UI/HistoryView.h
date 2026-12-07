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
        setBufferedToImage(true);
        startTimerHz(idleRate);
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
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(screenClip))
                paintPlot(g, screen);
        }
        // The frame casts a shadow over the graph, not just its background.
        paintDisplayLighting(g);
        // Labels float above the recessed display and its inset shading.
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(screenClip))
                paintPlotLabels(g, screen);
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

    static float gainY(juce::Rectangle<float> lane, const history::GainScale& scale, bool cut, float gain)
    {
        const float inset = std::min(9.0f, lane.getHeight()*0.08f);
        const float depth = inset + (lane.getHeight()-2.0f*inset)*std::clamp(gain/scale.maximum, 0.0f, 1.0f);
        return cut ? lane.getY()+depth : lane.getBottom()-depth;
    }

    void paintPlot(juce::Graphics& g, juce::Rectangle<float> screen)
    {
        const auto zones = regions(screen);
        const auto plot = zones.programme;
        if (plot.getWidth() <= 0.0f || plot.getHeight() < 2.0f) return;
        for (int i = 1; i < 8; ++i)
        {
            const float x = screen.getX() + screen.getWidth()*i/8.0f;
            drawGridLine(g, screen, x, false, 0.45f);
        }
        const auto gainGrid = [&](juce::Rectangle<float> lane, const history::GainScale& scale, bool cut)
        {
            const int step = scale.tickStep(lane.getHeight());
            for (int db = 0; db <= scale.maximum; db += step)
                drawGridLine(g, lane, gainY(lane, scale, cut, static_cast<float>(db)), true, 0.6f);
        };
        gainGrid(zones.cut, timeline.cutScale, true);
        gainGrid(zones.lift, timeline.liftScale, false);
        const float pixelsPerLu = plot.getHeight() / (timeline.scale.high - timeline.scale.low);
        const auto yForLUFS = [&](float value) { return plot.getY() + (timeline.scale.high - value) * pixelsPerLu; };
        tick = timeline.scale.tickStep(plot.getHeight(), tick);
        for (int level = tick * static_cast<int>(std::ceil(timeline.scale.low / tick)); level <= timeline.scale.high; level += tick)
            drawGridLine(g, plot, yForLUFS(static_cast<float>(level)), true, 0.60f);

        const auto targetY = yForLUFS(timeline.target);
        const auto xForTime = [&plot, this](double time)
        {
            return plot.getRight() - plot.getWidth() * static_cast<float>((timeline.clock.time - time) / history::windowSeconds);
        };

        g.setColour(colours::target);
        if (targetY >= plot.getY() && targetY <= plot.getBottom())
            g.drawLine(plot.getX(), targetY, plot.getRight(), targetY, 1.5f);

        upwardArea.path.clear();
        downwardArea.path.clear();
        limiterArea.path.clear();
        for (auto* trace : { &audibleLine, &upwardLine, &downwardLine, &limiterLine, &quietCutLine, &quietLiftLine }) trace->clear();
        const float top = plot.getY() + 1.0f, bottom = plot.getBottom() - 1.0f;
        juce::ColourGradient ink(rawColour(), plot.getX(), 0.0f, rawColour(), plot.getRight(), 0.0f, false);
        juce::Colour lastColour = rawColour();
        double lastPosition = -1.0;
        bool varied = false;
        const auto stop = [&](double position, juce::Colour colour)
        {
            if (position <= 0.0) ink.setColour(0, colour);
            else if (position >= 1.0) ink.setColour(ink.getNumColours()-1, colour);
            else ink.addColour(position, colour);
        };
        const auto colourAt = [&](float x, const history::Sample& point)
        {
            const double at = std::clamp(static_cast<double>((x-plot.getX()) / plot.getWidth()), 0.0, 1.0);
            const auto colour = rawColour().interpolatedWith(colours::pregain, point.pregainMix)
                                           .interpolatedWith(colours::silence, point.silenceMix);
            if (lastPosition < 0.0) ink.setColour(0, colour);
            else if (lastColour != colour)
            {
                varied = true;
                stop(lastPosition, lastColour);
                stop(at, colour);
            }
            lastColour = colour;
            lastPosition = at;
        };
        history::visibleSegments(timeline.samples, timeline.clock.time, [&](const auto& a, const auto& b, float reduction)
        {
            const float left = xForTime(a.time), right = xForTime(b.time);
            colourAt(left, a);
            colourAt(right, b);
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
                const auto edge = [&](Trace& line, bool cut, float offset0, float offset1, bool active)
                {
                    if (!active) return;
                    const auto lane = cut ? zones.cut : zones.lift;
                    const auto& scale = cut ? timeline.cutScale : timeline.liftScale;
                    const juce::Point<float> start { x0, gainY(lane, scale, cut, offset0) };
                    if (line.started && line.end.x == x0 && line.end != start) line.add(line.end, start);
                    line.add(start, { x1, gainY(lane, scale, cut, offset1) });
                };
                edge(limiterLine, true, reduction, reduction, reduction > 0.0f);
                edge(downwardLine, true, e0.downward, e1.downward, e0.downward > reduction || e1.downward > reduction);
                edge(upwardLine, false, e0.upward, e1.upward, e0.upward > 0.0f || e1.upward > 0.0f);
                edge(quietCutLine, true, e0.cutTotal(), e1.cutTotal(), e0.silenceCut > 0.0f || e1.silenceCut > 0.0f);
                edge(quietLiftLine, false, e0.liftTotal(), e1.liftTotal(), e0.silenceLift > 0.0f || e1.silenceLift > 0.0f);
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

        upwardArea.finish();
        downwardArea.finish();
        limiterArea.finish();
        {
            juce::Graphics::ScopedSaveState save(g);
            clipTo(g, plot);
            fill(g, upwardArea.path, colours::upward);
            fill(g, downwardArea.path, colours::downward);
            fill(g, limiterArea.path, colours::limiter);
        }
        stroke(g, upwardLine.path, colours::upward);
        stroke(g, downwardLine.path, colours::downward);
        stroke(g, limiterLine.path, colours::limiter);
        stroke(g, quietCutLine.path, colours::silence);
        stroke(g, quietLiftLine.path, colours::silence);
        if (audibleLine.started)
        {
            if (varied)
            {
                ink.setColour(ink.getNumColours()-1, lastColour);
                g.setGradientFill(ink);
            }
            else g.setColour(lastColour);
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
        const auto labels = [&](juce::Rectangle<float> lane, const history::GainScale& scale, bool cut)
        {
            juce::Graphics::ScopedSaveState save(g);
            clipTo(g, lane);
            const auto area = lane.reduced(labelPadding, 0.0f);
            auto axis = area.withTrimmedLeft(std::max(0.0f, area.getWidth()-54.0f));
            const int step = scale.tickStep(lane.getHeight());
            for (int db = 0; db <= scale.maximum; db += step)
            {
                const float y = gainY(lane, scale, cut, static_cast<float>(db));
                drawShadowedAxisLabel(g, fonts.make(15.0f), juce::String(cut ? "-" : "+") + juce::String(db),
                                      axis.withHeight(16.0f).withY(y-8.0f),
                                      (cut ? colours::downward : colours::upward).interpolatedWith(colours::text, 0.38f));
            }
        };
        labels(zones.cut, timeline.cutScale, true);
        labels(zones.lift, timeline.liftScale, false);
        const auto screen = zones.programme;
        juce::Graphics::ScopedSaveState save(g);
        clipTo(g, screen);
        auto labelArea = screen.reduced(labelPadding);
        if (labelArea.isEmpty()) return;
        const auto axis = labelArea.removeFromRight(juce::jmin(40.0f, labelArea.getWidth()));
        const auto font = fonts.make(15.0f);
        drawShadowedAxisLabel(g, font, "LUFS", axis.withHeight(16.0f),
                              colours::text.withAlpha(0.80f));

        const float pixelsPerLu = screen.getHeight() / (timeline.scale.high - timeline.scale.low);
        if (tick > 0)
        {
            for (int level = tick * static_cast<int>(std::ceil(timeline.scale.low / tick)); level <= timeline.scale.high; level += tick)
            {
                const auto y = screen.getY() + (timeline.scale.high - static_cast<float>(level)) * pixelsPerLu;
                // Leave room for the LUFS caption and keep tick labels away from the rounded corners.
                if (y + 8.0f > axis.getBottom() || y - 8.0f < axis.getY() + 20.0f) continue;
                drawShadowedAxisLabel(g, font, juce::String(level), axis.withY(y - 8.0f).withHeight(16.0f),
                                      colours::text.withAlpha(0.85f));
            }
        }

        if (timeline.display != history::Display::graph)
        {
            const auto message = timeline.display == history::Display::waitingForPlayback ? "Waiting for playback" : "Waiting for signal";
            const float height = std::clamp(screen.getWidth()*0.085f, 24.0f, 36.0f);
            juce::GlyphArrangement glyphs;
            glyphs.addFittedText(fonts.make(height), message, screen.getX()+6.0f, screen.getY(),
                                 screen.getWidth()-12.0f, screen.getHeight(), juce::Justification::centred, 1);
            juce::Path lettering;
            glyphs.createPath(lettering);
            const auto offset = screen.getCentre() - lettering.getBounds().getCentre();
            lettering.applyTransform(juce::AffineTransform::translation(offset.x, offset.y));
            juce::DropShadow(juce::Colours::black.withAlpha(0.85f), 7, { 0, 3 }).drawForPath(g, lettering);
            g.setColour(colours::text);
            g.fillPath(lettering);
        }
    }

    static void drawShadowedAxisLabel(juce::Graphics& g, const juce::Font& font,
                                      const juce::String& text, juce::Rectangle<float> bounds,
                                      juce::Colour colour)
    {
        if (bounds.isEmpty()) return;
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(font, text, bounds.getX(), bounds.getY(), bounds.getWidth(),
                             bounds.getHeight(), juce::Justification::centredRight, 1, 1.0f);
        const auto ink = glyphs.getBoundingBox(0, -1, false);
        if (ink.isEmpty()) return;

        // One feathered ellipse per label, sized to its actual glyphs. Scale a
        // unit radial gradient into an ellipse instead of rasterising a blur.
        const auto shadow = ink.expanded(labelShadowPaddingX, labelShadowPaddingY)
                               .translated(0.0f, labelShadowOffsetY);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(juce::AffineTransform::scale(shadow.getWidth() * 0.5f, shadow.getHeight() * 0.5f)
                               .translated(shadow.getCentreX(), shadow.getCentreY()));
            const auto dark = juce::Colours::black.withAlpha(labelShadowOpacity);
            juce::ColourGradient gradient(dark, juce::Point<float>(0.0f, 0.0f),
                                          juce::Colours::transparentBlack, juce::Point<float>(1.0f, 0.0f), true);
            gradient.addColour(0.20, dark.withMultipliedAlpha(0.92f));
            gradient.addColour(0.40, dark.withMultipliedAlpha(0.65f));
            gradient.addColour(0.60, dark.withMultipliedAlpha(0.30f));
            gradient.addColour(0.80, dark.withMultipliedAlpha(0.08f));
            g.setGradientFill(gradient);
            g.fillEllipse(-1.0f, -1.0f, 2.0f, 2.0f);
        }
        g.setColour(colour);
        glyphs.draw(g);
    }

    static constexpr float labelPadding = 8.0f;
    static constexpr float labelShadowPaddingX = 14.0f;
    static constexpr float labelShadowPaddingY = 10.0f;
    static constexpr float labelShadowOffsetY = 1.0f;
    static constexpr float labelShadowOpacity = 0.40f;

    static constexpr float gridVignetteWidth = 108.0f;
    static constexpr float gridVignetteFraction = 0.33f;

    static float smoothstep(float t)
    {
        t = juce::jlimit(0.0f, 1.0f, t);
        return t * t * (3.0f - 2.0f * t);
    }

    static float gridFadeWidth(float length)
    {
        return juce::jmin(gridVignetteWidth, length * gridVignetteFraction);
    }

    // A separable vignette: the gradient fades along each line, and its
    // perpendicular position controls the opacity of the entire line.
    // No intermediate image, and no fading of labels or loudness traces.
    static void drawGridLine(juce::Graphics& g, juce::Rectangle<float> plot,
                             float position, bool horizontal, float opacity)
    {
        const auto crossStart = horizontal ? plot.getY() : plot.getX();
        const auto crossLength = horizontal ? plot.getHeight() : plot.getWidth();
        const auto crossFade = gridFadeWidth(crossLength);
        if (crossFade <= 0.0f) return;
        const auto crossDistance = juce::jmin(position - crossStart,
                                             crossStart + crossLength - position);
        opacity *= smoothstep(crossDistance / crossFade);
        if (opacity <= 0.0f) return;

        const auto start = horizontal ? juce::Point<float>(plot.getX(), position)
                                      : juce::Point<float>(position, plot.getY());
        const auto length = horizontal ? plot.getWidth() : plot.getHeight();
        if (length <= 0.0f) return;
        const auto end = horizontal ? start.translated(length, 0.0f)
                                    : start.translated(0.0f, length);
        const auto fadeFraction = gridFadeWidth(length) / length;
        const auto colour = colours::border.withAlpha(opacity);
        const auto transparent = colour.withAlpha(0.0f);
        juce::ColourGradient gradient(transparent, start, transparent, end, false);
        // Sample a smoothstep instead of using a hard linear transition.
        for (int i = 1; i <= 4; ++i)
        {
            const auto t = static_cast<float>(i) / 4.0f;
            const auto c = colour.withAlpha(opacity * smoothstep(t));
            gradient.addColour(fadeFraction * t, c);
            gradient.addColour(1.0f - fadeFraction * t, c);
        }
        g.setGradientFill(gradient);
        const auto pixel = static_cast<float>(juce::roundToInt(position));
        if (horizontal)
            g.fillRect(start.x, pixel, length, 1.0f);
        else
            g.fillRect(pixel, start.y, 1.0f, length);
    }



    static constexpr int idleRate = 15;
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

    void timerCallback() override
    {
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
            startTimerHz(active ? history::refreshRate : idleRate);
        }
        if (result.repaint && showing) repaint();
    }

    const Fonts& fonts;
    dsp::HistoryQueue& queue;
    const std::atomic<float>* target;
    history::Timeline timeline;
    bool fastTimer = false;
    int tick = 0, laneHeight = 0;
    Band downwardArea, upwardArea, limiterArea;
    Trace audibleLine, downwardLine, upwardLine, limiterLine, quietCutLine, quietLiftLine;
};
}
