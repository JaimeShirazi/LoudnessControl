#pragma once

#include "UiCommon.h"
#include "HistoryData.h"
#include "../Parameters.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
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
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (bounds.isEmpty()) return;
        const auto shortSide = juce::jmin(bounds.getWidth(), bounds.getHeight());
        const auto radius = juce::jmin(frameCornerRadius, shortSide * 0.5f);
        const auto rimWidth = juce::jmin(frameThickness, shortSide * 0.25f);
        const auto screen = bounds.reduced(rimWidth);
        const auto screenRadius = juce::jmax(0.0f, radius - rimWidth);

        g.setColour(colours::panel);
        g.fillRoundedRectangle(bounds, radius);
        g.setColour(colours::plot);
        g.fillRoundedRectangle(screen, screenRadius);
        juce::Path screenClip;
        screenClip.addRoundedRectangle(screen, screenRadius);
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(screenClip))
                paintPlot(g, screen);
        }
        // The frame casts a shadow over the graph, not just its background.
        paintFrameLighting(g, bounds, radius, rimWidth);
        // Labels float above the recessed display and its inset shading.
        {
            juce::Graphics::ScopedSaveState screenState(g);
            if (g.reduceClipRegion(screenClip))
                paintPlotLabels(g, screen);
        }
    }

    void resized() override { frameLighting = juce::Image(); }

private:
    void paintPlot(juce::Graphics& g, juce::Rectangle<float> plot)
    {
        if (plot.isEmpty()) return;
        const float pixelsPerLu = plot.getHeight() / (scale.high - scale.low);
        const auto yForLUFS = [&](float value) { return plot.getY() + (scale.high - value) * pixelsPerLu; };
        tick = scale.tickStep(plot.getHeight(), tick);
        for (int level = tick * static_cast<int>(std::ceil(scale.low / tick)); level <= scale.high; level += tick)
            drawGridLine(g, plot, yForLUFS(static_cast<float>(level)), true, 0.60f);

        for (int i = 1; i < 8; ++i)
        {
            const auto x = plot.getX() + plot.getWidth() * i / 8.0f;
            drawGridLine(g, plot, x, false, 0.45f);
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
    }

    void paintPlotLabels(juce::Graphics& g, juce::Rectangle<float> screen)
    {
        // These insets only position text; the data and grid use the entire screen.
        auto labelArea = screen.reduced(labelPadding);
        if (labelArea.isEmpty()) return;
        const auto axis = labelArea.removeFromRight(juce::jmin(40.0f, labelArea.getWidth()));
        const auto caption = labelArea.removeFromTop(16.0f);
        const auto font = fonts.make(15.0f);
        drawShadowedAxisLabel(g, font, "LUFS", axis.withHeight(16.0f),
                              colours::text.withAlpha(0.80f));

        if (visibleRange.reduction > 0.0f && !caption.isEmpty())
        {
            g.setFont(font);
            g.setColour(colours::limiter);
            g.drawText("Limiter  0 dB", caption.toNearestInt(), juce::Justification::centredLeft, false);
        }

        const float pixelsPerLu = screen.getHeight() / (scale.high - scale.low);
        if (tick > 0)
        {
            for (int level = tick * static_cast<int>(std::ceil(scale.low / tick)); level <= scale.high; level += tick)
            {
                const auto y = screen.getY() + (scale.high - static_cast<float>(level)) * pixelsPerLu;
                // Leave room for the LUFS caption and keep tick labels away from the rounded corners.
                if (y + 8.0f > axis.getBottom() || y - 8.0f < axis.getY() + 20.0f) continue;
                drawShadowedAxisLabel(g, font, juce::String(level), axis.withY(y - 8.0f).withHeight(16.0f),
                                      colours::text.withAlpha(0.85f));
            }
        }

        g.setFont(fonts.make(14.0f));
        g.setColour(colours::silence);
        for (const auto& region : excludedRegions)
        {
            // Avoid the caption and scale labels, but don't reserve graph space for them.
            const auto textRegion = region.getIntersection(labelArea);
            // Never shrink, wrap or truncate the label to fit a narrow region.
            if (textRegion.getWidth() >= exclusionLabelWidth + 16.0f && textRegion.getHeight() >= 30.0f)
                g.drawText(exclusionLabel, textRegion.reduced(8.0f, 4.0f).withHeight(22.0f).toNearestInt(),
                           juce::Justification::centred, false);
        }
        if (samples.empty() && !labelArea.isEmpty())
        {
            g.setColour(colours::text.withAlpha(0.65f));
            g.drawFittedText("Waiting for loudness measurements",
                labelArea.withHeight(26.0f).toNearestInt(), juce::Justification::centredLeft, 1);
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

    // Match the current radial dial's approximately 10 logical pixel ring.
    static constexpr float frameThickness = 10.0f;
    static constexpr float frameCornerRadius = 24.0f;
    static constexpr float labelPadding = 8.0f;
    static constexpr float labelShadowPaddingX = 14.0f;
    static constexpr float labelShadowPaddingY = 10.0f;
    static constexpr float labelShadowOffsetY = 1.0f;
    static constexpr float labelShadowOpacity = 0.40f;

    // Same environment as ControlGroup. The inner lip faces the opposite way.
    static constexpr float frameTopLight = 0.6f;
    static constexpr float frameBottomLight = 0.35f;
    static constexpr float frameSideLight = 0.07f;
    static constexpr float frameHorizontalFalloff = 0.35f;
    static constexpr float frameCornerLightPower = 1.2f;
    static constexpr float frameOuterBevelWidth = 2.25f;
    static constexpr float frameFresnelPower = 1.4f;
    static constexpr float frameInnerBevelStrength = 0.75f; // Relative to the outer bevel.
    static constexpr float frameInnerShade = 0.27f;
    static constexpr float insetShadowWidth = 24.0f;
    static constexpr float insetShadowTop = 0.36f;
    static constexpr float insetShadowBottom = 0.19f;
    static constexpr float insetShadowSides = 0.25f;
    static constexpr float insetShadowDecay = 2.5f;

    static constexpr float gridVignetteWidth = 108.0f;
    static constexpr float gridVignetteFraction = 0.33f;
    static constexpr int maxFrameMaskDimension = 2048;

    static float smoothstep(float t)
    {
        t = juce::jlimit(0.0f, 1.0f, t);
        return t * t * (3.0f - 2.0f * t);
    }

    static float fresnelFalloff(float distance, float width)
    {
        if (width <= 0.0f || distance >= width) return 0.0f;
        const auto u = 1.0f - juce::jlimit(0.0f, 1.0f, distance / width);
        return std::pow(1.0f - std::sqrt(juce::jmax(0.0f, 1.0f - u * u)),
                        frameFresnelPower);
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

    void paintFrameLighting(juce::Graphics& g, juce::Rectangle<float> bounds,
                            float radius, float rimWidth)
    {
        const auto rasterScale = juce::jmin(
            juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor()),
            static_cast<float>(maxFrameMaskDimension) / juce::jmax(getWidth(), getHeight()));
        const auto width = juce::jmax(1, static_cast<int>(std::ceil(getWidth() * rasterScale)));
        const auto height = juce::jmax(1, static_cast<int>(std::ceil(getHeight() * rasterScale)));
        if (!frameLighting.isValid() || frameLighting.getWidth() != width
            || frameLighting.getHeight() != height)
            rebuildFrameLighting(width, height, bounds, radius, rimWidth);

        g.setOpacity(1.0f);
        g.drawImage(frameLighting, getLocalBounds().toFloat());
    }

    void rebuildFrameLighting(int width, int height, juce::Rectangle<float> bounds,
                              float radius, float rimWidth)
    {
        // One static overlay holds the white frame reflections and the black
        // inset shadow. Rebuild only on resize or physical resolution changes.
        frameLighting = juce::Image(juce::Image::ARGB, width, height, true,
                                    juce::SoftwareImageType());
        const auto halfWidth = bounds.getWidth() * 0.5f;
        const auto halfHeight = bounds.getHeight() * 0.5f;
        const auto centre = bounds.getCentre();
        const auto pixelWidth = static_cast<float>(getWidth()) / width;
        const auto pixelHeight = static_cast<float>(getHeight()) / height;
        const auto pixelReach = juce::jmax(pixelWidth, pixelHeight);
        const auto reach = rimWidth + insetShadowWidth;

        // x is premultiplied white, y is total alpha. Black contributes only
        // to alpha. A common quantisation threshold keeps RGB <= alpha.
        const auto sample = [&](float x, float y) -> juce::Point<float>
        {
            const auto localX = x - centre.x;
            const auto localY = y - centre.y;
            const auto qx = std::abs(localX) - (halfWidth - radius);
            const auto qy = std::abs(localY) - (halfHeight - radius);
            const auto ox = juce::jmax(0.0f, qx);
            const auto oy = juce::jmax(0.0f, qy);
            const auto cornerDistance = std::sqrt(ox * ox + oy * oy);
            const auto depth = radius - cornerDistance
                - juce::jmin(0.0f, juce::jmax(qx, qy));
            if (depth < 0.0f || depth >= reach) return {};

            const auto normalY = cornerDistance > 0.0f ? oy / cornerDistance
                : (qy >= qx ? 1.0f : 0.0f);
            const bool upper = localY < 0.0f;
            const auto direction = std::pow(normalY, frameCornerLightPower);
            const auto horizontal = juce::jlimit(0.0f, 1.0f, std::abs(localX) / halfWidth);
            const auto centreWeight = 1.0f - frameHorizontalFalloff * horizontal * horizontal;

            if (depth >= rimWidth)
            {
                // Overhead light makes the upper inner wall cast the darkest
                // shadow. The rounded corners smoothly turn into the sides.
                const auto t = (depth - rimWidth) / insetShadowWidth;
                const auto strength = juce::jmap(direction, insetShadowSides,
                                                upper ? insetShadowTop : insetShadowBottom);
                return { 0.0f, strength * std::exp(-insetShadowDecay * t) * (1.0f - t) };
            }

            const auto outerLight = juce::jmap(direction * centreWeight, frameSideLight,
                                              upper ? frameTopLight : frameBottomLight);
            const auto innerLight = juce::jmap(direction * centreWeight, frameSideLight,
                                              upper ? frameBottomLight : frameTopLight);
            const auto bevelProfile = [rimWidth](float distance)
            {
                const auto bevel = 1.0f - smoothstep(distance / juce::jmin(frameOuterBevelWidth, rimWidth));
                return juce::jmax(bevel, 0.50f * fresnelFalloff(distance, rimWidth));
            };
            const auto innerDistance = rimWidth - depth;
            const auto innerRim = fresnelFalloff(innerDistance, rimWidth * 0.65f);
            // Both lips share the same bevel profile. The inner lip is mirrored
            // in distance and light direction, with independent strength.
            const auto reflected = juce::jlimit(0.0f, 1.0f,
                outerLight * bevelProfile(depth)
                + outerLight * 0.12f * std::sin(juce::MathConstants<float>::pi * depth / rimWidth)
                + frameInnerBevelStrength * innerLight * bevelProfile(innerDistance));
            const auto shaded = frameInnerShade * innerRim
                * juce::jmap(direction, 0.65f, upper ? 1.0f : 0.35f);
            return { reflected, reflected + shaded * (1.0f - reflected) };
        };

        juce::Image::BitmapData bitmap(frameLighting, juce::Image::BitmapData::writeOnly);
        for (int row = 0; row < height; ++row)
        {
            const auto y = (static_cast<float>(row) + 0.5f) * pixelHeight;
            const auto dy = std::abs(y - centre.y);
            auto* dst = bitmap.getLinePointer(row);
            for (int column = 0; column < width; ++column)
            {
                const auto x = (static_cast<float>(column) + 0.5f) * pixelWidth;
                const auto dx = std::abs(x - centre.x);
                if (dx < halfWidth - radius - reach - pixelReach
                    && dy < halfHeight - radius - reach - pixelReach)
                    continue;

                auto light = sample(x, y);
                // Supersample the narrow frame and both rounded boundaries;
                // the soft inner shadow is smooth enough at the pixel centre.
                if (juce::jmin(halfWidth - dx, halfHeight - dy) <= rimWidth + pixelReach
                    || (dx >= halfWidth - radius - pixelReach
                        && dy >= halfHeight - radius - pixelReach))
                {
                    const auto sx = pixelWidth * 0.25f;
                    const auto sy = pixelHeight * 0.25f;
                    const auto a = sample(x - sx, y - sy);
                    const auto b = sample(x + sx, y - sy);
                    const auto c = sample(x - sx, y + sy);
                    const auto d = sample(x + sx, y + sy);
                    light = { (a.x + b.x + c.x + d.x) * 0.25f,
                              (a.y + b.y + c.y + d.y) * 0.25f };
                }

                auto hash = static_cast<std::uint32_t>(column) * 0x8da6b343u
                          ^ static_cast<std::uint32_t>(row) * 0xd8163841u;
                hash ^= hash >> 16;
                hash *= 0x7feb352du;
                hash ^= hash >> 15;
                const auto rounding = static_cast<float>(hash & 0xffffu) / 65536.0f;
                const auto quantise = [rounding](float v)
                {
                    return static_cast<juce::uint8>(juce::jlimit(0, 255,
                        static_cast<int>(v * 255.0f + rounding)));
                };
                const auto white = quantise(light.x);
                juce::PixelARGB pixel;
                pixel.setARGB(quantise(light.y), white, white, white);
                std::memcpy(dst + column * bitmap.pixelStride, &pixel, sizeof(pixel));
            }
        }
    }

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

    juce::Image frameLighting;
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
