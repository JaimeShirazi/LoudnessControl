#pragma once

#include "DisplayFrame.h"
#include "HistoryData.h"

namespace loudness::ui
{
class SpectralView final : public DisplayFrame, private juce::Timer
{
public:
    SpectralView(const Fonts& fonts, dsp::HistoryQueue& historyToUse)
        : history(historyToUse), fonts(fonts), labelFont(fonts.make(15.0f, Fonts::Style::numeric))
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

    void setDeltaMonitoring(bool enabled)
    {
        if (showDelta == enabled) return;
        showDelta = enabled;
        if (showDelta) deltaRange.reset();
        tick = 0;
        repaint();
    }

    void refreshRenderingMode()
    {
        DisplayFrame::resized();
        const int rate = UiPreferences::simpleGui() ? 30 : dsp::SpectrumFrame::framesPerSecond;
        history.spectrum().setFrameRate(static_cast<unsigned>(rate));
        if (!frozen) startTimerHz(rate);
        repaint();
    }

    void refreshLanguage()
    {
        labelFont = fonts.make(15.0f, Fonts::Style::numeric);
        updateFrequencyLabels();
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
        const bool wide = getWidth() > getHeight();
        const auto clip = paintDisplayBackground(g);
        {
            juce::Graphics::ScopedSaveState save(g);
            if (g.reduceClipRegion(clip))
            {
                const auto plot = clip.getBounds().reduced(1.0f);
                if (wide)
                {
                    // Map frequency from low to high across the view and level from bottom to top.
                    g.addTransform(juce::AffineTransform(0.0f, -1.0f, plot.getRight(),
                                                         -1.0f, 0.0f, plot.getBottom()));
                    paintPlot(g, { 0.0f, 0.0f, plot.getHeight(), plot.getWidth() });
                }
                else paintPlot(g, plot);
            }
        }
        paintDisplayLighting(g);
        if (wide) paintWideLabels(g, clip);
        else if (showDelta) paintDeltaLabels(g, clip);
        else paintEdgeLabels(g, labelFont, clip, highLabel, lowLabel, true);
    }

private:
    using Queue = dsp::SpectrumQueue;
    using Frame = Queue::Frame;
    using Curve = std::array<juce::Point<float>, Frame::bands>;
    using Levels = std::array<Frame::Powers, Frame::stageCount>;

    void updateFrequencyLabels()
    {
        if (labelRate == 0) return;
        const double nyquist = labelRate * 0.5;
        const auto khz = juce::String(nyquist / 1000.0, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        highLabel = trValue(text::frequencyKhzFormat, khz);
        // The bottom band is the low-pass remainder of the octave tree.
        lowLabel = trValue(text::frequencyHzFormat, juce::String(juce::roundToInt(nyquist / (1 << (Frame::bands-1)))));
    }

    void timerCallback() override
    {
        const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        const auto dt = std::clamp(now - lastWall, 0.0, 0.15);
        lastWall = now;
        const auto stream = history.currentStream();
        bool changed = false;
        if (stream != activeStream)
        {
            activeStream = stream;
            hasFrame = false;
            scale = {};
            deltaRange.reset();
            tick = 0;
            changed = true;
        }
        const auto rate = history.getSampleRate();
        if (rate != labelRate)
        {
            labelRate = rate;
            updateFrequencyLabels();
            changed = true;
        }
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
            changed |= updateLevels(newest, dt);
            idle = 0;
        }
        else if (hasFrame && ++idle >= 6)
        {
            hasFrame = false;
            changed = true;
        }
        if (showDelta) changed |= deltaRange.follow(hasFrame && idle < 2 ? measuredDelta : 0.0f, dt);
        if (changed) repaint();
    }

    bool updateLevels(const Frame& frame, double dt)
    {
        float peak = 0.0f;
        for (const auto& stage : frame.power)
            peak = std::max(peak, *std::max_element(stage.begin(), stage.end()));
        const float floor = std::max(1.0e-10f, peak * 1.0e-7f);
        float lowest = 0.0f, highest = 0.0f, maxDelta = 0.0f;
        bool supported = false, changed = false;
        for (std::size_t stage = 0; stage < levels.size(); ++stage)
            for (int band = 0; band < Frame::bands; ++band)
            {
                const float power = frame.power[stage][band];
                const float db = 10.0f * std::log10(std::max(floor, power));
                changed |= levels[stage][band] != db;
                levels[stage][band] = db;
                if (power <= floor) continue;
                const float relative = db - frame.musicReferenceDb[band];
                if (!supported) lowest = highest = relative;
                lowest = std::min(lowest, relative);
                highest = std::max(highest, relative);
                supported = true;
            }
        musicReferenceDb = frame.musicReferenceDb;
        for (int band = 0; band < Frame::bands; ++band)
            maxDelta = std::max(maxDelta, std::abs(levels[Frame::output][band] - levels[Frame::input][band]));

        if (supported) changed |= scale.advance(lowest, highest, true, dt);
        measuredDelta = maxDelta;
        changed |= hasFrame != supported;
        hasFrame = supported;
        return changed;
    }

    template <typename Value>
    static Curve makeCurve(juce::Rectangle<float> plot, float low, float high, Value&& value)
    {
        Curve curve {};
        for (int i = 0; i < Frame::bands; ++i)
        {
            const float fraction = std::clamp((value(i)-low)/(high-low), 0.0f, 1.0f);
            curve[i] = { plot.getX() + fraction * plot.getWidth(),
                         plot.getY() + plot.getHeight() * i / (Frame::bands-1) };
        }
        return curve;
    }

    void paintGrid(juce::Graphics& g, juce::Rectangle<float> plot, float low, float high)
    {
        const auto colour = colours::display(colours::border);
        const auto setInk = [&](juce::Point<float> first, juce::Point<float> last)
        {
            if (useFlatRendering(*this))
            {
                g.setColour(colour.withAlpha(0.29f));
                return;
            }
            juce::ColourGradient shade(colour.withAlpha(0.08f), first, colour.withAlpha(0.08f), last, false);
            shade.addColour(0.24, colour.withAlpha(0.55f));
            shade.addColour(0.76, colour.withAlpha(0.55f));
            g.setGradientFill(shade);
        };
        tick = showDelta ? 6 : history::Scale::tickStep(high-low, plot.getWidth(), tick);
        setInk(plot.getTopLeft(), plot.getBottomLeft());
        for (int db = tick * static_cast<int>(std::ceil(low/tick)); db < high; db += tick)
        {
            if (db <= low || (showDelta && db == 0)) continue;
            const float x = plot.getX() + plot.getWidth()*(db-low)/(high-low);
            g.fillRect(x, plot.getY(), 1.0f, plot.getHeight());
        }
        setInk(plot.getTopLeft(), plot.getTopRight());
        const float octaveHeight = plot.getHeight()/(Frame::bands-1);
        const int octaveStep = std::max(1, static_cast<int>(std::ceil(25.0f/octaveHeight)));
        for (int band = octaveStep; band < Frame::bands-1; band += octaveStep)
            g.fillRect(plot.getX(), plot.getY()+octaveHeight*band, plot.getWidth(), 1.0f);
    }

    void paintPlot(juce::Graphics& g, juce::Rectangle<float> plot)
    {
        if (plot.isEmpty()) return;
        const float low = showDelta ? -deltaRange.extent() : scale.low;
        const float high = showDelta ? deltaRange.extent() : scale.high;
        const auto curve = [&](auto value) { return makeCurve(plot, low, high, value); };
        if (showDelta)
        {
            if (hasFrame)
            {
                const auto net = [&](int i) { return levels[Frame::output][i] - levels[Frame::input][i]; };
                const auto zero = curve([](int) { return 0.0f; });
                const auto tonal = curve([&](int i)
                {
                    const auto total = net(i);
                    return std::clamp(levels[Frame::tonal][i] - levels[Frame::input][i],
                                      std::min(0.0f, total), std::max(0.0f, total));
                });
                fillChange(g, zero, tonal, colours::tonal, 1.0f);
                fillChange(g, tonal, curve(net), colours::bandwidth, 1.0f);
            }
            paintGrid(g, plot, low, high);
            g.setColour(colours::display(colours::border).withAlpha(0.92f));
            g.drawLine(plot.getCentreX(), plot.getY(), plot.getCentreX(), plot.getBottom(), 1.0f);
            return;
        }
        paintGrid(g, plot, low, high);
        if (!hasFrame) return;
        const auto relative = [&](auto stage)
        {
            return curve([&](int i) { return levels[stage][i] - musicReferenceDb[i]; });
        };
        const auto input = relative(Frame::input);
        const auto tonal = relative(Frame::tonal);
        const auto output = relative(Frame::output);
        fillChange(g, input, tonal, colours::tonal);
        fillChange(g, tonal, output, colours::bandwidth);

        juce::Path line;
        line.startNewSubPath(output.front());
        for (std::size_t i = 1; i < output.size(); ++i) line.lineTo(output[i]);
        g.setColour(colours::trace);
        g.strokePath(line, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    }

    void paintWideLabels(juce::Graphics& g, const juce::Path& clip) const
    {
        juce::Graphics::ScopedSaveState save(g);
        if (!g.reduceClipRegion(clip)) return;
        const auto bounds = clip.getBounds().reduced(7.0f, 4.0f);
        if (bounds.isEmpty()) return;
        const float height = std::min(16.0f, bounds.getHeight()*0.5f);
        auto bottom = bounds.withTop(bounds.getBottom()-height);
        const auto colour = colours::display(colours::text).withAlpha(0.85f);
        const auto font = labelFont.withHeight(std::min(labelFont.getHeight(), height));
        const float edgeWidth = bounds.getWidth() / (showDelta ? 3.0f : 2.0f);
        drawShadowedAxisLabel(g, font, lowLabel, bottom.removeFromLeft(edgeWidth),
                              colour, juce::Justification::centredLeft);
        drawShadowedAxisLabel(g, font, highLabel, bottom.removeFromRight(edgeWidth),
                              colour, juce::Justification::centredRight);
        if (showDelta)
        {
            const int limit = juce::roundToInt(deltaRange.extent());
            drawShadowedAxisLabel(g, font, trValue(text::decibelsFormat, "+" + juce::String(limit)), bounds.withHeight(height),
                                  colour, juce::Justification::centred);
            drawShadowedAxisLabel(g, font, trValue(text::decibelsFormat, juce::String(-limit)), bottom,
                                  colour, juce::Justification::centred);
        }
    }

    void paintDeltaLabels(juce::Graphics& g, const juce::Path& clip) const
    {
        juce::Graphics::ScopedSaveState save(g);
        if (!g.reduceClipRegion(clip)) return;
        const auto bounds = clip.getBounds().reduced(7.0f, 4.0f);
        const float height = std::min(16.0f, bounds.getHeight()/3.0f);
        const auto colour = colours::display(colours::text).withAlpha(0.85f);
        drawShadowedAxisLabel(g, labelFont, highLabel, bounds.withHeight(height), colour, juce::Justification::centred);
        drawShadowedAxisLabel(g, labelFont, lowLabel, bounds.withTop(bounds.getBottom()-height),
                              colour, juce::Justification::centred);
        const float rail = std::min(32.0f, bounds.getWidth()*0.40f);
        const float rowHeight = std::min(height, (bounds.getHeight()-2.0f*height-4.0f)*0.5f);
        if (rail < 5.0f || rowHeight <= 0.0f) return;
        const auto font = labelFont.withHeight(std::min({ labelFont.getHeight(), rowHeight, rail*0.48f }));
        const auto drawSide = [&](int value, bool left)
        {
            auto area = juce::Rectangle<float>(left ? bounds.getX() : bounds.getRight()-rail,
                                               bounds.getCentreY()-rowHeight, rail, 2.0f*rowHeight);
            const auto align = left ? juce::Justification::centredLeft : juce::Justification::centredRight;
            drawShadowedAxisLabel(g, font, juce::String(value), area.removeFromTop(rowHeight), colour, align);
            drawShadowedAxisLabel(g, font, trUnit("dB"), area, colour, align);
        };
        const int limit = juce::roundToInt(deltaRange.extent());
        drawSide(-limit, true);
        drawSide(limit, false);
    }

    dsp::HistoryQueue& history;
    const Fonts& fonts;
    juce::Font labelFont;
    juce::String highLabel, lowLabel;
    unsigned labelRate = 0;
    Levels levels {};
    Frame::Powers musicReferenceDb {};
    history::Scale scale;
    history::SteppedDeltaRange deltaRange { 9.0f, 12.0f, 3.0f };
    float measuredDelta = 0.0f;
    std::uint32_t activeStream = 0;
    double lastWall = 0.0;
    int idle = 0, tick = 0;
    bool hasFrame = false, frozen = false, showDelta = false;
};
}
