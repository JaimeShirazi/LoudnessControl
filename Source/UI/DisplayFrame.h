#pragma once

#include "UiCommon.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace loudness::ui
{
class DisplayFrame : public juce::Component
{
public:
    void paint(juce::Graphics& g) override
    {
        if (getLocalBounds().toFloat().reduced(0.5f).isEmpty()) return;
        paintDisplayBackground(g);
        paintDisplayLighting(g);
    }

    void resized() override { frameLighting = juce::Image(); }

protected:
    juce::Path paintDisplayBackground(juce::Graphics& g) const
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const auto screen = bounds.reduced(rimFor(bounds));
        const auto radius = radiusFor(bounds);
        const auto screenRadius = juce::jmax(0.0f, radius - rimFor(bounds));
        g.setColour(colours::display(colours::panel));
        g.fillRoundedRectangle(bounds, radius);
        g.setColour(colours::display(colours::plot));
        g.fillRoundedRectangle(screen, screenRadius);
        juce::Path clip;
        clip.addRoundedRectangle(screen, screenRadius);
        return clip;
    }

    void paintDisplayLighting(juce::Graphics& g, bool drawInnerOutline = true)
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (useFlatRendering(*this))
        {
            g.setColour(colours::display(colours::border));
            g.drawRoundedRectangle(bounds, radiusFor(bounds), 1.0f);
            const auto rim = rimFor(bounds);
            if (drawInnerOutline)
                g.drawRoundedRectangle(bounds.reduced(juce::jmax(0.0f, rim - 0.5f)),
                                       juce::jmax(0.0f, radiusFor(bounds) - rim), 1.0f);
            return;
        }
        paintFrameLighting(g, bounds, radiusFor(bounds), rimFor(bounds));
    }

    static float gridFadeWidth(float length)
    {
        return juce::jmin(108.0f, length * 0.33f);
    }

    // A separable vignette: the gradient fades along each line, and its
    // perpendicular position controls the opacity of the entire line.
    // No intermediate image, and no fading of labels or loudness traces.
    void drawGridLine(juce::Graphics& g, juce::Rectangle<float> plot,
                      float position, bool horizontal, float opacity) const
    {
        if (useFlatRendering(*this))
        {
            g.setColour(colours::display(colours::border).withAlpha(0.48f*opacity));
            const auto pixel = juce::roundToInt(position);
            if (horizontal) g.drawHorizontalLine(pixel, plot.getX(), plot.getRight());
            else g.drawVerticalLine(pixel, plot.getY(), plot.getBottom());
            return;
        }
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

    template <std::size_t points>
    static void fillChange(juce::Graphics& g, const std::array<juce::Point<float>, points>& from,
                           const std::array<juce::Point<float>, points>& to, juce::Colour colour, float alpha = 0.48f)
    {
        juce::Path area;
        area.setUsingNonZeroWinding(false);
        for (std::size_t i = 1; i < points; ++i)
        {
            if (from[i-1].x == to[i-1].x && from[i].x == to[i].x) continue;
            area.startNewSubPath(from[i-1]);
            area.lineTo(from[i]);
            area.lineTo(to[i]);
            area.lineTo(to[i-1]);
            area.closeSubPath();
        }
        g.setColour(colours::display(colour).withAlpha(alpha));
        g.fillPath(area);
    }

    void drawShadowedAxisLabel(juce::Graphics& g, const juce::Font& font,
                               const juce::String& text, juce::Rectangle<float> bounds,
                               juce::Colour colour,
                               juce::Justification alignment = juce::Justification::centredRight) const
    {
        if (bounds.isEmpty()) return;
        if (useFlatRendering(*this))
        {
            g.setColour(colour);
            g.setFont(font);
            g.drawFittedText(text, bounds.toNearestInt(), alignment, 1);
            return;
        }
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(font, text, bounds.getX(), bounds.getY(), bounds.getWidth(),
                             bounds.getHeight(), alignment, 1, 1.0f);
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

    void paintEdgeLabels(juce::Graphics& g, const juce::Font& font, const juce::Path& clip,
                         const juce::String& upper, const juce::String& lower, bool onRight) const
    {
        juce::Graphics::ScopedSaveState state(g);
        if (!g.reduceClipRegion(clip)) return;
        const auto bounds = clip.getBounds().reduced(7.0f, 4.0f);
        const float height = juce::jmin(16.0f, bounds.getHeight() * 0.5f);
        const auto align = onRight ? juce::Justification::centredRight : juce::Justification::centredLeft;
        const auto colour = colours::text.withAlpha(0.85f);
        drawShadowedAxisLabel(g, font, upper, bounds.withHeight(height), colour, align);
        drawShadowedAxisLabel(g, font, lower, bounds.withTop(bounds.getBottom()-height), colour, align);
    }

private:
    static constexpr float labelShadowPaddingX = 14.0f;
    static constexpr float labelShadowPaddingY = 10.0f;
    static constexpr float labelShadowOffsetY = 1.0f;
    static constexpr float labelShadowOpacity = 0.40f;

    static float radiusFor(juce::Rectangle<float> bounds)
    {
        return juce::jmin(frameCornerRadius, 0.5f * juce::jmin(bounds.getWidth(), bounds.getHeight()));
    }

    static float rimFor(juce::Rectangle<float> bounds)
    {
        return juce::jmin(frameThickness, 0.25f * juce::jmin(bounds.getWidth(), bounds.getHeight()));
    }

    // Match the current radial dial's approximately 10 logical pixel ring.
    static constexpr float frameThickness = 10.0f;
    static constexpr float frameCornerRadius = 24.0f;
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

                juce::Point<float> light;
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
                else
                    light = sample(x, y);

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

    juce::Image frameLighting;
};

}
