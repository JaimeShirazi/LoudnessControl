#pragma once

#include "DisplayFrame.h"
#include "HistoryData.h"

namespace loudness::ui
{
class ImagingView final : public DisplayFrame, private juce::Timer
{
public:
    ImagingView(const Fonts& fontsToUse, dsp::HistoryQueue& historyToUse)
        : history(historyToUse), fonts(fontsToUse) {}

    ~ImagingView() override
    {
        stopTimer();
        history.imaging().setListening(false);
    }

    void setDeltaMonitoring(bool enabled)
    {
        if (showDelta == enabled) return;
        showDelta = enabled;
        if (showDelta)
        {
            centreRange.reset();
            widthRange.reset();
        }
        if (idle < 6) updateImages(latest, 1.0);
        repaint();
    }

    void refreshRenderingMode()
    {
        DisplayFrame::resized();
        const int rate = UiPreferences::simpleGui() ? 30 : dsp::ImagingFrame::framesPerSecond;
        history.imaging().setFrameRate(static_cast<unsigned>(rate));
        if (isVisible() && !frozen) startTimerHz(rate);
        repaint();
    }

    void setFrozen(bool next)
    {
        if (frozen == next) return;
        frozen = next;
        updateMonitoring();
    }

    void paint(juce::Graphics& g) override
    {
        if (getLocalBounds().toFloat().reduced(0.5f).isEmpty()) return;
        const bool wide = getWidth() > getHeight();
        const auto clip = paintDisplayBackground(g);
        {
            juce::Graphics::ScopedSaveState save(g);
            if (g.reduceClipRegion(clip))
            {
                const auto plot = clip.getBounds().reduced(1.0f);
                if (showDelta) paintDelta(g, plot);
                else if (wide)
                {
                    // Rotate the profile so the left channel is at the left and energy rises from the bottom.
                    g.addTransform(juce::AffineTransform(0.0f, -1.0f, plot.getRight(),
                                                         1.0f, 0.0f, plot.getY()));
                    paintProfile(g, { 0.0f, 0.0f, plot.getHeight(), plot.getWidth() });
                }
                else paintProfile(g, plot);
            }
        }
        paintDisplayLighting(g);
        if (showDelta) return;
        const auto font = fonts.make(15.0f);
        if (wide)
        {
            juce::Graphics::ScopedSaveState save(g);
            if (!g.reduceClipRegion(clip)) return;
            const auto bounds = clip.getBounds().reduced(7.0f, 4.0f);
            auto row = bounds.withHeight(std::min(16.0f, bounds.getHeight()*0.5f));
            const auto colour = colours::text.withAlpha(0.85f);
            drawShadowedAxisLabel(g, font, tr(text::left), row.removeFromLeft(row.getWidth()*0.5f),
                                  colour, juce::Justification::centredLeft);
            drawShadowedAxisLabel(g, font, tr(text::right), row, colour, juce::Justification::centredRight);
        }
        else paintEdgeLabels(g, font, clip, tr(text::right), tr(text::left), false);
    }

private:
    void visibilityChanged() override { updateMonitoring(); }

    void updateMonitoring()
    {
        auto& queue = history.imaging();
        if (!isVisible() || frozen)
        {
            stopTimer();
            queue.setListening(false);
            return;
        }
        dsp::ImagingFrame stale;
        for (unsigned i = 0; i < dsp::ImagingQueue::capacity && queue.pop(stale); ++i) {}
        queue.setListening(true);
        refreshRenderingMode();
    }

    static constexpr int points = 17;
    using Profile = std::array<double, points>;
    using Curve = std::array<juce::Point<float>, points>;
    using Slices = std::array<dsp::ImagingFrame::Energy, dsp::ImagingFrame::slices>;
    struct Change { double shift = 0.0, width = 1.0; bool widthKnown = true; };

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

    template <typename Place>
    static void placeComponents(const Slices& slices, Place&& place)
    {
        for (const auto& e : slices)
        {
            const double total = e.left + e.right;
            if (total <= 1.0e-14) continue;
            const double l = std::sqrt(e.left), r = std::sqrt(e.right);
            const double pan = (r-l)/(r+l);
            // In-phase correlated energy supports a narrow phantom image.
            // Diffuse and anticorrelated energy is shown toward the edges.
            const double coherent = l*r > 1.0e-8*total ? std::clamp(e.cross/(l*r), 0.0, 1.0) : 1.0;
            place(coherent*total, pan, 0.28);
            place((1.0-coherent)*e.right, 0.82, 0.68);
            place((1.0-coherent)*e.left, -0.82, 0.68);
        }
    }

    static Profile fromSlices(const Slices& slices)
    {
        Profile result {};
        placeComponents(slices, [&](double power, double position, double radius)
        {
            spread(result, power, position, radius);
        });
        return result;
    }

    static Change describeChange(const dsp::ImagingFrame& frame)
    {
        if (frame.before == frame.after) return {};
        struct Shape { double power, centre, spread; };
        const auto describe = [](const Slices& slices)
        {
            Shape shape {};
            double first = 0.0, second = 0.0;
            placeComponents(slices, [&](double power, double position, double)
            {
                shape.power += power;
                first += power*position;
                second += power*position*position;
            });
            if (shape.power > 1.0e-14)
            {
                shape.centre = first/shape.power;
                // Measure spread about each image's own centre. A simple
                // pan move should not count as a change in width.
                shape.spread = std::sqrt(std::max(0.0, second/shape.power - shape.centre*shape.centre));
            }
            return shape;
        };
        const auto dry = describe(frame.before), wet = describe(frame.after);
        if (std::min(dry.power, wet.power) <= 1.0e-14) return {};
        constexpr double widthFloor = 0.02;
        if (dry.spread < widthFloor)
            return { wet.centre-dry.centre, 1.0, wet.spread < widthFloor };
        return { wet.centre-dry.centre, wet.spread/dry.spread, true };
    }

    bool updateImages(const dsp::ImagingFrame& frame, double follow)
    {
        if (showDelta)
        {
            const auto measured = describeChange(frame);
            const double shift = delta.shift + follow*(measured.shift-delta.shift);
            const double width = delta.widthKnown && measured.widthKnown
                ? delta.width + follow*(measured.width-delta.width) : measured.width;
            const bool changed = delta.shift != shift || delta.width != width || delta.widthKnown != measured.widthKnown;
            delta = { shift, width, measured.widthKnown };
            return changed;
        }

        const auto dry = fromSlices(frame.before);
        const auto wet = frame.before == frame.after ? dry : fromSlices(frame.after);
        bool changed = false;
        for (int j = 0; j < points; ++j)
        {
            const double nextBefore = before[j] + follow*(dry[j]-before[j]);
            const double nextAfter = after[j] + follow*(wet[j]-after[j]);
            changed |= before[j] != nextBefore || after[j] != nextAfter;
            before[j] = nextBefore;
            after[j] = nextAfter;
        }
        return changed;
    }

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes()*0.001;
        const double dt = std::clamp(now-lastWall, 0.0, 0.15);
        lastWall = now;
        const auto stream = history.currentStream();
        auto& queue = history.imaging();
        bool changed = false;
        if (activeStream != stream)
        {
            activeStream = stream;
            before = after = {};
            delta = {};
            centreRange.reset();
            widthRange.reset();
            idle = 6;
            changed = true;
        }
        dsp::ImagingFrame frame;
        bool received = false;
        for (unsigned i = 0; i < dsp::ImagingQueue::capacity && queue.pop(frame); ++i)
        {
            if (frame.stream != activeStream) continue;
            latest = frame;
            changed |= updateImages(frame, idle >= 6 ? 1.0 : 0.46);
            received = true;
            idle = 0;
        }
        if (!received && idle < 6 && ++idle == 6)
        {
            before = after = {};
            delta = {};
            changed = true;
        }
        if (showDelta) changed |= updateDeltaRange(dt);
        if (changed) repaint();
    }

    bool updateDeltaRange(double dt)
    {
        const float shift = idle < 2 ? static_cast<float>(100.0*std::abs(delta.shift)) : 0.0f;
        const float width = idle < 2 && delta.widthKnown ? static_cast<float>(100.0*std::abs(delta.width-1.0)) : 0.0f;
        const bool centreChanged = centreRange.follow(shift, dt);
        return widthRange.follow(width, dt) || centreChanged;
    }

    void paintDeltaGrid(juce::Graphics& g, juce::Rectangle<float> lane, float range) const
    {
        const auto grid = lane.expanded(4.0f, 0.0f);
        const auto tickAt = [&](float value, float opacity)
        {
            const float x = lane.getCentreX() + lane.getWidth()*0.5f*value/range;
            drawGridLine(g, grid, x, false, opacity);
        };
        tickAt(0.0f, 0.60f);
        // Thin only when the 10-point guides would be less than two pixels apart.
        const float step = 10.0f * std::max(1.0f, std::ceil(range/(2.5f*std::max(1.0f, lane.getWidth()))));
        for (float tick = step; tick <= range; tick += step)
        {
            tickAt(-tick, 0.32f);
            tickAt(tick, 0.32f);
        }
    }

    static float arrowEnd(juce::Graphics& g, float edge, float y, float direction, float room,
                          float halfHeight, bool inward = false)
    {
        // Below a few pixels the chevron has no depth and reads as an end cap.
        const float depth = std::clamp((room-3.0f)*0.65f, 0.0f, 7.0f);
        const float tip = inward ? edge+direction*depth : edge;
        const float base = tip-direction*depth;
        juce::Path head;
        head.startNewSubPath(base, y-halfHeight);
        head.lineTo(tip, y);
        head.lineTo(base, y+halfHeight);
        g.strokePath(head, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
        return tip;
    }

    void paintDelta(juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        if (plot.isEmpty()) return;
        drawGridLine(g, plot, plot.getCentreY(), true, 0.60f);
        auto upper = plot.removeFromTop(plot.getHeight()*0.5f);
        auto lower = plot;
        const float sideInset = std::min(7.0f, upper.getWidth()*0.1f);
        upper.reduce(sideInset, 2.0f);
        lower.reduce(sideInset, 2.0f);
        const float labelHeight = std::min(18.0f, upper.getHeight()*0.40f);
        if (labelHeight <= 0.0f || upper.isEmpty()) return;
        const auto shiftLabel = upper.removeFromBottom(labelHeight);
        const auto widthLabel = lower.removeFromBottom(labelHeight);
        const float panExtent = centreRange.extent();
        const float widthExtent = widthRange.extent();
        paintDeltaGrid(g, upper, panExtent);
        paintDeltaGrid(g, lower, widthExtent);
        const auto pink = colours::display(colours::spatial);
        g.setColour(pink);

        const int shifted = juce::roundToInt(100.0*delta.shift);
        const float from = upper.getCentreX(), y = upper.getCentreY();
        const float movement = upper.getWidth()*0.5f
            * std::clamp(static_cast<float>(100.0*delta.shift)/panExtent, -1.0f, 1.0f);
        if (shifted != 0 && !upper.isEmpty())
        {
            const float end = from+movement;
            g.drawLine(from, y, end, y, 1.8f);
            arrowEnd(g, end, y, movement < 0.0f ? -1.0f : 1.0f, std::abs(movement), std::min(4.0f, upper.getHeight()*0.25f));
        }

        const double widthChange = 100.0*(delta.width-1.0);
        const int widthPercent = juce::roundToInt(100.0*delta.width);
        const float extent = lower.getWidth()*0.5f
            * std::min(1.0f, static_cast<float>(std::abs(widthChange))/widthExtent);
        if (delta.widthKnown && widthPercent != 100 && !lower.isEmpty())
        {
            const float left = lower.getCentreX()-extent, right = lower.getCentreX()+extent;
            const float axisY = lower.getCentreY();
            const float halfHeight = std::min(4.0f, lower.getHeight()*0.25f);
            const bool narrower = widthChange < 0.0;
            const float leftTip = arrowEnd(g, left, axisY, narrower ? 1.0f : -1.0f, extent, halfHeight, narrower);
            const float rightTip = arrowEnd(g, right, axisY, narrower ? -1.0f : 1.0f, extent, halfHeight, narrower);
            g.drawLine(leftTip, axisY, rightTip, axisY, 1.8f);
        }

        auto shiftText = trValue(text::percentFormat, juce::String(std::abs(shifted)));
        if (shifted != 0)
            shiftText = trValue(text::stereoShiftFormat, shiftText).replace("{direction}", tr(shifted < 0 ? text::left : text::right));
        const auto widthText = delta.widthKnown ? trValue(text::percentFormat, juce::String(widthPercent))
                                                : tr(text::widthUnavailable);
        const auto font = fonts.make(std::min(15.0f, labelHeight), Fonts::Style::numeric);
        drawShadowedAxisLabel(g, font, shiftText, shiftLabel, pink, juce::Justification::centred);
        drawShadowedAxisLabel(g, font, widthText, widthLabel, pink, juce::Justification::centred);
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
    const Fonts& fonts;
    Profile before {}, after {};
    dsp::ImagingFrame latest;
    Change delta;
    history::SteppedDeltaRange centreRange { 10.0f, 25.0f, 25.0f }, widthRange { 10.0f, 25.0f, 25.0f };
    double lastWall = 0.0;
    std::uint32_t activeStream = 0;
    int idle = 6;
    bool frozen = false, showDelta = false;
};
}
