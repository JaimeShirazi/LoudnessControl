#pragma once

#include "UiCommon.h"
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <utility>

namespace loudness::ui
{
class ValueDial : public juce::Slider, private juce::Timer
{
public:
    enum class Shape { radial, vertical };
    enum class ShadowPart { dial, title, all };

    struct Style
    {
        Shape shape = Shape::radial;
        juce::Colour accent = colours::neutral;
        juce::String units;
        int decimalPlaces = 0;
    };

    // Optional presentation mapping: the Slider and its host attachment retain
    // their original units, range and value. Only the readout/editor are mapped.
    struct Readout
    {
        double value;
        juce::String units;
        juce::Colour colour;
        bool showPositiveSign = false;
    };

    using ReadoutFormatter = std::function<Readout(double)>;
    using ReadoutParser = std::function<std::optional<double>(double, const juce::String&)>;

    void setReadoutMapping(ReadoutFormatter formatter, ReadoutParser parser,
                           const juce::String& allowedCharacters)
    {
        readoutFormatter = std::move(formatter);
        readoutParser = std::move(parser);
        editor.setInputRestrictions(32, allowedCharacters);
        editor.setKeyboardType(juce::TextInputTarget::textKeyboard);
        repaint();
    }

    ValueDial(const Fonts& fontsToUse, juce::String titleToUse, Style styleToUse)
        : juce::Slider(titleToUse), fonts(fontsToUse), title(std::move(titleToUse)),
          style(std::move(styleToUse))
    {
        setTitle(title);
        setSliderStyle(juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        setNumDecimalPlacesToDisplay(style.decimalPlaces);
        setTextValueSuffix(style.units);
        setWantsKeyboardFocus(true);
        setScrollWheelEnabled(false);

        editor.setName(title + " value");
        editor.setTitle(title + " value");
        editor.setJustification(juce::Justification::centred);
        editor.setSelectAllWhenFocused(true);
        editor.setIndents(2, 0);
        editor.setBorder(juce::BorderSize<int>(2));
        editor.setInputRestrictions(32, "0123456789.-+");
        editor.setColour(juce::TextEditor::backgroundColourId, colours::plot);
        editor.setColour(juce::TextEditor::textColourId, style.accent);
        editor.setColour(juce::TextEditor::outlineColourId, colours::track);
        editor.setColour(juce::TextEditor::focusedOutlineColourId, style.accent);
        editor.onReturnKey = [this] { finishEditing(true, true); };
        editor.onEscapeKey = [this] { finishEditing(false, true); };
        editor.onFocusLost = [this]
        {
            if (!editor.hasKeyboardFocus(true)) finishEditing(true, false);
        };
        addChildComponent(editor);
    }

    ~ValueDial() override
    {
        stopTimer();
        editor.onReturnKey = nullptr;
        editor.onEscapeKey = nullptr;
        editor.onFocusLost = nullptr;
        drag.reset();
    }

    void setRange(double minimum, double maximum, double step = 0.0)
    {
        jassert(maximum > minimum);
        if (maximum <= minimum) return;
        juce::Slider::setRange(minimum, maximum, step);
        setNumDecimalPlacesToDisplay(style.decimalPlaces);
        // Some mobile decimal keyboards have no minus key.
        editor.setKeyboardType(minimum < 0.0 ? juce::TextInputTarget::textKeyboard
                                            : juce::TextInputTarget::decimalKeyboard);
        repaint();
    }

    void setDefaultValue(double value) { setDoubleClickReturnValue(true, value); }

    // Keep the existing binding API; ValueDial is now itself the native Slider.
    juce::Slider& getSlider() { return *this; }
    const juce::Slider& getSlider() const { return *this; }

    // A constraint on user interaction and presentation, not on the host's range.
    // The host may retain a requested value above this maximum.
    void setUserMaximum(std::optional<double> maximum)
    {
        if (userMaximum == maximum) return;
        userMaximum = maximum;
        if (activeSource)
            dragAmount = juce::jmin(dragAmount, valueToProportionOfLength(getUserMaximum()));
        repaint();
    }

    // Used by read-only linked controls. Does not update the Slider or its attachment.
    void setDisplayOverride(std::optional<double> value)
    {
        if (displayOverride == value) return;
        displayOverride = value;
        repaint();
    }

    double getDisplayedValue() const
    {
        return juce::jlimit(getMinimum(), getUserMaximum(), displayOverride.value_or(getValue()));
    }

    void endInteraction() { cancelInteraction(); }

    bool hasShadow() const { return style.shape == Shape::radial && isVisible(); }

    // Called in dial-local coordinates. The group renders each part separately
    // so their alpha masks can be combined without accumulating darkness.
    void paintShadow(juce::Graphics& g, ShadowPart part = ShadowPart::all) const
    {
        if (!hasShadow()) return;
        if (part != ShadowPart::title)
        {
            const auto geometry = getGeometry();
            if (!geometry.bounds.isEmpty())
                drawRadialShadow(g, geometry.bounds, geometry.thickness);
        }
        if (part != ShadowPart::dial)
            drawTitleShadow(g);
    }

    void paint(juce::Graphics& g) override
    {
        const auto geometry = getGeometry();
        if (!geometry.bounds.isEmpty())
        {
            const auto amount = static_cast<float>(juce::jlimit(0.0, 1.0,
                                                    valueToProportionOfLength(getDisplayedValue())));
            if (style.shape == Shape::radial)
                drawRadial(g, geometry, amount);
            else
                drawVertical(g, geometry, amount);
        }

        // The title shares the upper glow margin, but stays above the lighting.
        g.setColour(colours::text);
        g.setFont(fonts.make(style.shape == Shape::radial ? 21.0f : 15.0f));
        g.drawFittedText(title, getLocalBounds().removeFromTop(labelHeight()),
                         juce::Justification::centred, 1);
        if (geometry.bounds.isEmpty()) return;

        if (!editor.isVisible())
        {
            if (style.shape == Shape::radial)
                drawRadialValueText(g, geometry);
            else
            {
                const auto readout = getReadout();
                if (const auto stacked = getStackedReadout(geometry, readout))
                {
                    g.setColour(readout.colour);
                    g.fillPath(stacked->primary);
                    g.setColour(colours::text.withAlpha(secondaryReadoutOpacity));
                    g.fillPath(stacked->secondary);
                }
                else
                {
                    g.setColour(readout.colour);
                    g.setFont(fonts.make(geometry.fontHeight));
                    g.drawFittedText(getDisplayText(dragChangedValue), geometry.valueBounds.toNearestInt(),
                                     juce::Justification::centred, 1, 0.6f);
                }
            }
        }
    }

    void resized() override
    {
        juce::Slider::resized();
        const auto geometry = getGeometry();
        editor.setBounds(geometry.valueBounds.toNearestInt());
        if (geometry.fontHeight > 0.0f)
            editor.setFont(fonts.make(geometry.fontHeight));
    }

    void mouseEnter(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseMove(const juce::MouseEvent& e) override
    {
        if (e.source.canHover())
            setMouseCursor(isEnabled() && isOverValue(e.position)
                ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!isEnabled() || activeSource || (!e.mods.isLeftButtonDown() && e.source.isMouse()))
            return;
        stopTimer();
        if (editor.isVisible()) finishEditing(true, false);
        grabKeyboardFocus();
        activeSource = e.source;
        dragChangedValue = false;
        lastPosition = e.position;
        pressedValue = isOverValue(e.position);
        dragAmount = valueToProportionOfLength(getDisplayedValue());
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!activeSource || *activeSource != e.source || !isEnabled()) return;
        if (!drag)
        {
            // Small movements are taps, not edits. The same rule applies to touch.
            if (e.position.getDistanceFrom(lastPosition) < 4.0f) return;
            drag.emplace(*this);
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        }
        const auto sensitivity = e.mods.isShiftDown() ? 0.1 : 1.0;
        dragAmount = juce::jlimit(0.0, valueToProportionOfLength(getUserMaximum()), dragAmount
                    + (lastPosition.y - e.position.y) * sensitivity / dragDistance);
        lastPosition = e.position;
        const auto previousValue = getDisplayedValue();
        setValue(juce::jmin(proportionOfLengthToValue(dragAmount), getUserMaximum()),
                 juce::sendNotificationSync);

        // Latch precision mode only after a drag actually changes the displayed value.
        if (!dragChangedValue && activeSource && *activeSource == e.source && drag
            && getDisplayedValue() != previousValue)
        {
            dragChangedValue = true;
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!activeSource || *activeSource != e.source) return;
        const bool wasDragged = drag.has_value() || e.mouseWasDraggedSinceMouseDown();
        dragChangedValue = false;
        activeSource.reset();
        drag.reset();
        if (!wasDragged && isEnabled() && getLocalBounds().toFloat().contains(e.position))
        {
            if (e.getNumberOfClicks() >= 2)
            {
                if (isDoubleClickReturnEnabled()) applyUserValue(getDoubleClickReturnValue());
            }
            else if (pressedValue && isOverValue(e.position))
            {
                // A double-click must reset even when it is over the number.
                // Wait only for the platform's double-click window, not an update loop.
                startTimer(juce::jmax(1, juce::MouseEvent::getDoubleClickTimeout()
                                          - e.getLengthOfMousePress()));
            }
        }
        mouseMove(e);
        repaint();
    }

    // Reset is handled on release so a second press can still become a drag.
    void mouseDoubleClick(const juce::MouseEvent&) override {}

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (!isEnabled() || activeSource) return false;
        if (key == juce::KeyPress::returnKey)
        {
            stopTimer();
            beginEditing();
            return true;
        }
        const auto code = key.getKeyCode();
        if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        {
            stopTimer();
            applyUserValue(code == juce::KeyPress::homeKey ? getMinimum() : getMaximum());
            return true;
        }
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey
            || code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey)
        {
            stopTimer();
            const auto direction = code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey ? 1.0 : -1.0;
            const auto step = getInterval() > 0.0 ? getInterval()
                : (getMaximum() - getMinimum()) * (key.getModifiers().isShiftDown() ? 0.001 : 0.01);
            applyUserValue(getDisplayedValue() + direction * step);
            return true;
        }
        return false;
    }

    void enablementChanged() override
    {
        juce::Slider::enablementChanged();
        if (!isEnabled()) cancelInteraction();
    }

    void visibilityChanged() override
    {
        if (!isShowing()) cancelInteraction();
    }

    void focusGained(FocusChangeType cause) override
    {
        juce::Slider::focusGained(cause);
        repaint();
    }

    void focusLost(FocusChangeType cause) override
    {
        stopTimer();
        juce::Slider::focusLost(cause);
        repaint();
    }

private:
    struct Geometry
    {
        juce::Rectangle<float> bounds, valueBounds;
        float thickness = 0.0f, fontHeight = 0.0f;
    };

    Geometry getGeometry() const
    {
        const auto available = getLocalBounds().withTrimmedTop(labelHeight()).toFloat();
        constexpr float radialSideInset = 4.0f;
        constexpr float radialTopInset = 2.0f;
        constexpr float radialBottomInset = 12.0f;
        constexpr float verticalInset = 6.0f;
        auto bounds = style.shape == Shape::radial
            ? available.withTrimmedTop(radialTopInset)
                       .withTrimmedBottom(radialBottomInset)
                       .reduced(radialSideInset, 0.0f)
            : available.reduced(verticalInset);
        if (bounds.isEmpty()) return {};
        const bool radial = style.shape == Shape::radial;
        const auto aspect = radial ? 1.0f : 1.2f;
        auto height = juce::jmin(bounds.getHeight(), bounds.getWidth() / aspect);
        auto centre = bounds.getCentre();
        if (radial)
        {
            // The face must stay below the title, but the glow may extend
            // behind it. Only the glow needs to fit within this component;
            // the owning group paints and clips the shadow independently.
            const auto full = getLocalBounds().toFloat().reduced(1.0f);
            const auto faceTop = available.getY() + radialTitleGap;
            const auto faceRadiusScale = 0.5f + radialStrokeRatio * faceOverhang;
            const auto lightingRadiusScale = 0.5f + radialStrokeRatio
                * (faceOverhang + insetGlowWidth);

            height = juce::jmin(juce::jmin(full.getWidth(), full.getHeight())
                                    / (2.0f * lightingRadiusScale),
                                (full.getBottom() - faceTop)
                                    / (faceRadiusScale + lightingRadiusScale));
            if (height <= 0.0f) return {};

            const auto lightingRadius = height * lightingRadiusScale;
            const auto minY = juce::jmax(full.getY() + lightingRadius,
                                        faceTop + height * faceRadiusScale);
            const auto maxY = full.getBottom() - lightingRadius;
            // Guard against rounding when the largest possible dial exactly fits.
            centre.y = juce::jlimit(minY, juce::jmax(minY, maxY), centre.y);
        }
        const auto thickness = height * radialStrokeRatio;
        auto shape = bounds.withSizeKeepingCentre(height * aspect, height).reduced(thickness * 0.5f);
        if (radial) shape.setCentre(centre);
        const auto fontHeight = height * (radial ? 0.18f : 0.29f);
        auto value = shape.withSizeKeepingCentre(juce::jmax(1.0f, shape.getWidth() - 2.0f * (thickness + 3.0f)),
                                                 juce::jmin(shape.getHeight(), fontHeight * 1.4f));
        return { shape, value, thickness, fontHeight };
    }

    static constexpr float radialStrokeRatio = 0.065f;
    static constexpr float faceOverhang = 0.5f; // Beyond the ring, in stroke widths.
    static constexpr float insetGlowWidth = 1.35f; // Visible falloff, in stroke widths.
    static constexpr float radialShadowWidth = 4.5f; // Beyond the face, in stroke widths.
    static constexpr float radialTitleGap = 2.0f; // Minimum gap between title bounds and face.

    void drawRadial(juce::Graphics& g, const Geometry& geometry, float amount)
    {
        const auto disc = geometry.bounds;
        const auto thickness = geometry.thickness;
        drawRadialInsetGlow(g, disc, thickness, amount);
        drawRadialFace(g, disc, thickness);
        g.setColour(colours::track);
        g.drawEllipse(disc, thickness);

        if (amount > 0.0f)
            drawRadialProgress(g, disc, thickness, amount);

        if (hasKeyboardFocus(false))
        {
            g.setColour(colours::text.withAlpha(0.8f));
            g.drawEllipse(disc.reduced(thickness), 1.0f);
        }
    }


    void drawTitleShadow(juce::Graphics& g) const
    {
        constexpr int titleShadowRadius = 4;
        constexpr float titleShadowSpread = 3.0f;
        constexpr float titleShadowStrength = 1.0f;

        const auto bounds = getLocalBounds()
            .removeFromTop(labelHeight()).toFloat();

        if (title.isEmpty() || bounds.isEmpty()) return;

        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(
            fonts.make(21.0f), title,
            bounds.getX(), bounds.getY(),
            bounds.getWidth(), bounds.getHeight(),
            juce::Justification::centred, 1);

        juce::Path path;
        glyphs.createPath(path);
        if (path.isEmpty()) return;

        // Leave room for both the spread and subsequent blur.
        const auto padding = static_cast<int>(
            std::ceil(titleShadowSpread)) + titleShadowRadius + 2;

        const auto maskBounds = path.getBounds()
            .getSmallestIntegerContainer().expanded(padding);

        juce::Image mask(
            juce::Image::SingleChannel,
            maskBounds.getWidth(), maskBounds.getHeight(),
            true, juce::SoftwareImageType());

        {
            juce::Graphics mg(mask);
            mg.setOrigin(-maskBounds.getX(), -maskBounds.getY());
            mg.setColour(juce::Colours::white);

            // Render the original glyphs.
            mg.fillPath(path);

            // Expand the silhouette equally in all directions.
            if (titleShadowSpread > 0.0f)
            {
                mg.strokePath(path, juce::PathStrokeType(
                    titleShadowSpread * 2.0f,
                    juce::PathStrokeType::curved,
                    juce::PathStrokeType::rounded));
            }
        }

        // Blur the expanded silhouette.
        const juce::DropShadow shadow(
            juce::Colours::black.withAlpha(titleShadowStrength),
            titleShadowRadius,
            maskBounds.getPosition());

        shadow.drawForImage(g, mask);
    }

    static void drawRadialShadow(juce::Graphics& g, juce::Rectangle<float> disc,
                                 float thickness)
    {
        constexpr int shadowGradientSteps = 16;

        const auto face = disc.expanded(thickness * (0.5f + faceOverhang));
        const auto faceRadius = face.getWidth() * 0.5f;
        const auto shadowWidth = thickness * radialShadowWidth;
        if (faceRadius <= 0.0f || shadowWidth <= 0.0f) return;

        const auto centre = face.getCentre();
        const auto reach = faceRadius + shadowWidth;
        // Full-strength mask; the group applies the final shadow opacity.
        const auto dark = juce::Colours::black;
        juce::ColourGradient shadow(dark, centre, juce::Colours::transparentBlack,
                                    centre.translated(reach, 0.0f), true);
        shadow.addColour(faceRadius / reach, dark);
        // Reversed smoothstep: a broad, soft shadow with a flat, transparent tail.
        for (int i = 1; i < shadowGradientSteps; ++i)
        {
            const auto t = static_cast<float>(i) / shadowGradientSteps;
            const auto falloff = (1.0f - t) * (1.0f - t) * (1.0f + 2.0f * t);
            shadow.addColour((faceRadius + shadowWidth * t) / reach,
                             juce::Colours::black.withAlpha(falloff));
        }

        // Subtle fade applied to the gradient that weakens the shadow from above.
        static const auto verticalMask = []
        {
            constexpr float topStrength = 0.4f;
            constexpr float bottomStrength = 1.0f;
            constexpr int resolution = 256;

            juce::Image mask(juce::Image::ARGB, 1, resolution,
                true, juce::SoftwareImageType());

            for (int y = 0; y < resolution; ++y)
            {
                const auto t = static_cast<float>(y) / (resolution - 1);
                const auto strength = juce::jmap(t, topStrength, bottomStrength);

                mask.setPixelAt(0, y, juce::Colours::white.withAlpha(strength));
            }

            return mask;
        }();

        g.setGradientFill(shadow);
        g.drawImage(verticalMask,
            face.expanded(shadowWidth),
            juce::RectanglePlacement::stretchToFit,
            true);
    }

    void drawRadialInsetGlow(juce::Graphics& g, juce::Rectangle<float> disc,
                             float thickness, float amount)
    {
        constexpr auto pi = juce::MathConstants<float>::pi;
        constexpr auto tau = juce::MathConstants<float>::twoPi;
        constexpr float insetNeutralOpacity = 0.16f;
        constexpr float insetAccentOpacity = 0.48f;
        constexpr float insetAccentSaturation = 0.85f;
        constexpr float insetAngularSpread = 6.0f; // Full transition length, in glow widths.
        constexpr float insetRadialDecay = 5.5f;
        constexpr float insetTailPower = 1.7f;
        constexpr bool insetDither = true; // Subtle, stable 8-bit quantisation dither.

        const auto lip = disc.expanded(thickness * (0.5f + faceOverhang));
        const auto lipRadius = lip.getWidth() * 0.5f;
        const auto glowWidth = thickness * insetGlowWidth;
        if (lipRadius <= 0.0f || glowWidth <= 0.0f) return;
        const auto reach = lipRadius + glowWidth;
        const auto glowBounds = lip.expanded(glowWidth);

        // Render only the glow into a temporary CPU-backed image, at the
        // actual graphics scale. The face and ring remain native vector paths.
        const auto scale = juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto size = juce::jlimit(1, 1024, static_cast<int>(std::ceil(2.0f * reach * scale)));
        const auto pixelSize = 2.0f * reach / static_cast<float>(size);
        const auto innerRadius = juce::jmax(0.0f, lipRadius - juce::jmax(thickness * 0.25f, 2.0f * pixelSize));
        const auto innerSquared = innerRadius * innerRadius;
        const auto outerSquared = reach * reach;

        const auto accent = style.accent
            .withSaturation(style.accent == colours::neutral
                ? style.accent.getSaturation() : insetAccentSaturation)
            .withBrightness(1.0f);
        const auto red = accent.getFloatRed();
        const auto green = accent.getFloatGreen();
        const auto blue = accent.getFloatBlue();
        amount = juce::jlimit(0.0f, 1.0f, amount);
        const auto halfSweep = pi * amount;
        const auto arcCentre = pi + halfSweep;
        const auto axisX = std::sin(arcCentre);
        const auto axisY = -std::cos(arcCentre);
        const auto spread = juce::jlimit(0.001f, pi * 0.5f,
                                         glowWidth * insetAngularSpread * 0.5f / lipRadius);

        // Same continuous circular blur as before, evaluated per sample rather
        // than quantised into angular sectors. The endpoints wrap seamlessly.
        const auto kernelCDF = [spread](float x)
        {
            const auto u = juce::jlimit(-1.0f, 1.0f, x / spread);
            if (u < 0.0f) return 0.5f * (u + 1.0f) * (u + 1.0f);
            return 1.0f - 0.5f * (1.0f - u) * (1.0f - u);
        };
        const auto coverage = [&](float x, float y)
        {
            if (amount <= 0.0f) return 0.0f;
            if (amount >= 1.0f) return 1.0f;
            const auto distance = std::abs(std::atan2(x * axisY - y * axisX,
                                                       x * axisX + y * axisY));
            float weight = 0.0f;
            for (int turn = -1; turn <= 1; ++turn)
            {
                const auto offset = turn * tau - distance;
                weight += kernelCDF(halfSweep + offset) - kernelCDF(-halfSweep + offset);
            }
            return juce::jlimit(0.0f, 1.0f, weight);
        };

        // A small local floating-point table avoids expensive exp/pow calls per
        // pixel. Linear interpolation here does not quantise the opacity.
        constexpr int falloffSamples = 256;
        float falloff[falloffSamples + 1];
        for (int i = 0; i <= falloffSamples; ++i)
        {
            const auto t = static_cast<float>(i) / falloffSamples;
            falloff[i] = std::exp(-insetRadialDecay * t) * std::pow(1.0f - t, insetTailPower);
        }
        const auto radialWeight = [&](float radius)
        {
            const auto t = juce::jlimit(0.0f, 1.0f, (radius - lipRadius) / glowWidth) * falloffSamples;
            const auto i = juce::jmin(falloffSamples - 1, static_cast<int>(t));
            return juce::jmap(t - static_cast<float>(i), falloff[i], falloff[i + 1]);
        };

        juce::Image glow(juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData bitmap(glow, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < size; ++y)
            {
                const auto dy = (static_cast<float>(y) + 0.5f) * pixelSize - reach;
                auto* row = bitmap.getLinePointer(y);
                for (int x = 0; x < size; ++x)
                {
                    const auto dx = (static_cast<float>(x) + 0.5f) * pixelSize - reach;
                    const auto squared = dx * dx + dy * dy;
                    // The face will cover the interior; the rest is transparent.
                    if (squared < innerSquared || squared >= outerSquared) continue;
                    const auto radial = radialWeight(std::sqrt(squared));
                    const auto white = radial * insetNeutralOpacity;
                    const auto coloured = radial * insetAccentOpacity * coverage(dx, dy);
                    // Composite both contributions in floating point BEFORE
                    // converting to 8-bit premultiplied ARGB, just once.
                    const auto neutral = white * (1.0f - coloured);
                    const auto alpha = coloured + neutral;

                    // Stable spatial dither breaks up low-opacity contour bands
                    // without changing the mean illumination or flickering.
                    float rounding = 0.5f;
                    if (insetDither)
                    {
                        auto hash = static_cast<std::uint32_t>(x) * 0x8da6b343u
                                  ^ static_cast<std::uint32_t>(y) * 0xd8163841u;
                        hash ^= hash >> 16;
                        hash *= 0x7feb352du;
                        hash ^= hash >> 15;
                        rounding = static_cast<float>(hash & 0xffffu) / 65536.0f;
                    }
                    const auto quantise = [rounding](float v)
                    {
                        return static_cast<juce::uint8>(juce::jlimit(0, 255,
                            static_cast<int>(v * 255.0f + rounding)));
                    };
                    juce::PixelARGB pixel;
                    // Already premultiplied: do NOT call pixel.premultiply().
                    pixel.setARGB(quantise(alpha), quantise(neutral + red * coloured),
                                  quantise(neutral + green * coloured), quantise(neutral + blue * coloured));
                    std::memcpy(row + x * bitmap.pixelStride, &pixel, sizeof(pixel));
                }
            }
        }

        g.setOpacity(1.0f);
        g.drawImage(glow, glowBounds);
    }

    void drawRadialFace(juce::Graphics& g, juce::Rectangle<float> disc,
                        float thickness)
    {
        constexpr float faceHighlightYOffset = 0.12f; // Fraction of face radius.
        constexpr float faceHighlightRadius = 1.10f;  // Fraction of face radius.
        constexpr float faceCentreLift = 0.025f;      // Blend towards white.
        constexpr float faceEdgeDarken = 0.08f;       // Blend towards black.
        constexpr float ringShadowStart = 0.76f;
        constexpr float ringShadowAlpha = 0.10f;
        constexpr float bottomBiasAlpha = 0.025f;

        const auto faceBounds = disc.expanded(thickness * (0.5f + faceOverhang));
        const auto centre = disc.getCentre();
        const auto faceRadius = (disc.getWidth() - thickness) * 0.5f;
        if (faceRadius <= 0.0f)
        {
            g.setColour(colours::plot);
            g.fillEllipse(faceBounds);
            return;
        }

        const auto faceBase = colours::plot;
        const auto faceBright = faceBase.interpolatedWith(juce::Colours::white, faceCentreLift);
        const auto faceDark = faceBase.interpolatedWith(juce::Colours::black, faceEdgeDarken);
        const auto highlightCentre = centre.translated(0.0f, -faceRadius * faceHighlightYOffset);

        // Extend the face beyond the full track, leaving a shaded outer lip.
        // Keep lighting anchored to the inner radius so its appearance is unchanged.
        juce::ColourGradient faceGradient(
            faceBright, highlightCentre, faceDark,
            highlightCentre.translated(faceRadius * faceHighlightRadius, 0.0f), true);
        faceGradient.addColour(0.45, faceBase.interpolatedWith(faceBright, 0.45f));
        faceGradient.addColour(0.78, faceBase);
        g.setGradientFill(faceGradient);
        g.fillEllipse(faceBounds);

        // A stationary inward shadow cast by the entire track, independent of progress.
        juce::ColourGradient ringShadow(
            juce::Colours::transparentBlack, centre,
            juce::Colours::black.withAlpha(ringShadowAlpha),
            centre.translated(faceRadius, 0.0f), true);
        ringShadow.addColour(ringShadowStart, juce::Colours::transparentBlack);
        g.setGradientFill(ringShadow);
        g.fillEllipse(faceBounds);

        // A little more shading on the lower half reinforces the overhead light.
        juce::ColourGradient bottomBias(
            juce::Colours::transparentBlack, centre.translated(0.0f, -faceRadius),
            juce::Colours::black.withAlpha(bottomBiasAlpha),
            centre.translated(0.0f, faceRadius), false);
        g.setGradientFill(bottomBias);
        g.fillEllipse(faceBounds);
    }

    struct RadialMaterial
    {
        juce::Colour coreTop, coreBottom, rim;
    };

    RadialMaterial getRadialMaterial() const
    {
        constexpr float coreSaturation = 1.0f;
        constexpr float coreTopBrightness = 0.95f;
        constexpr float coreBottomBrightness = 0.75f;
        constexpr float rimSaturation = 0.65f;
        constexpr float rimBrightness = 1.0f;

        const auto core = style.accent.withSaturation(juce::jmap(
            style.accent == colours::neutral ? 0.0f : coreSaturation,
            style.accent.getSaturation(), 1.0f));

        const auto rim = style.accent
            .withSaturation(style.accent == colours::neutral
                ? style.accent.getSaturation()
                : rimSaturation)
            .withBrightness(rimBrightness);

        return { core.withBrightness(coreTopBrightness),
                 core.withBrightness(coreBottomBrightness), rim };
    }

    void drawRadialValueText(juce::Graphics& g, const Geometry& geometry) const
    {
        // Fractions of the readout font height, so the bevel scales with the dial.
        constexpr float valueEdgeFalloff = 0.035f;
        constexpr float valueEdgeOffsetX = 0.0f;
        constexpr float valueEdgeOffsetY = 0.0125f;
        constexpr float valueEdgeStrength = 0.85f;

        const auto bounds = geometry.valueBounds.toNearestInt().toFloat();
        if (bounds.isEmpty() || geometry.fontHeight <= 0.0f) return;

        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(fonts.make(geometry.fontHeight), getDisplayText(dragChangedValue),
                            bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                            juce::Justification::centred, 1, 0.6f);

        juce::Path path;
        glyphs.createPath(path);
        if (path.isEmpty()) return;

        const auto material = getRadialMaterial();
        const auto glyphBounds = path.getBounds();
        if (glyphBounds.isEmpty()) return;

        // The same saturated core and vertical lighting as the ring, fitted
        // to the readout rather than spanning the whole dial.
        juce::Graphics::ScopedSaveState textState(g);
        juce::ColourGradient coreGradient(
            material.coreTop, glyphBounds.getTopLeft(),
            material.coreBottom, glyphBounds.getBottomLeft(), false);
        g.setGradientFill(coreGradient);
        g.fillPath(path);

        if (valueEdgeFalloff <= 0.0f || valueEdgeStrength <= 0.0f) return;

        const auto falloff = geometry.fontHeight * valueEdgeFalloff;
        const auto offsetX = geometry.fontHeight * valueEdgeOffsetX;
        const auto offsetY = geometry.fontHeight * valueEdgeOffsetY;

        // Blur the OUTSIDE of the glyphs, including their counters (holes).
        // The clip below admits only the part that falls inside the text.
        juce::Path outside;
        outside.setUsingNonZeroWinding(false);
        outside.addRectangle(glyphBounds.expanded(
            falloff + juce::jmax(std::abs(offsetX), std::abs(offsetY)) + 2.0f));
        outside.addPath(path);

        if (!g.reduceClipRegion(path)) return;

        // DropShadow has an integer blur radius and offset. Work in a higher
        // resolution coordinate space to retain subpixel-sized bevels.
        const auto shadowScale = juce::jlimit(3.0f, 4.0f,
            std::ceil(g.getInternalContext().getPhysicalPixelScaleFactor()));
        const auto radius = juce::jmax(1, juce::roundToInt(falloff * shadowScale));
        const juce::Point<int> offset(juce::roundToInt(offsetX * shadowScale),
                                      juce::roundToInt(offsetY * shadowScale));

        outside.applyTransform(juce::AffineTransform::scale(shadowScale));
        g.addTransform(juce::AffineTransform::scale(1.0f / shadowScale));

        const juce::DropShadow edge(material.rim.withAlpha(valueEdgeStrength),
                                    radius, offset);
        edge.drawForPath(g, outside);
    }

    void drawRadialProgress(juce::Graphics& g, juce::Rectangle<float> disc,
                            float thickness, float amount)
    {
        constexpr auto pi = juce::MathConstants<float>::pi;
        constexpr auto tau = juce::MathConstants<float>::twoPi;
        constexpr int gradientSteps = 16;

        constexpr float rimStrength = 1.0f;
        constexpr float rimPower = 1.25f;

        const auto centre = disc.getCentre();
        const auto radius = disc.getWidth() * 0.5f;
        const auto halfWidth = thickness * 0.5f;
        const auto outerRadius = radius + halfWidth;
        if (halfWidth <= 0.0f || radius <= halfWidth || amount <= 0.0f) return;

        const auto material = getRadialMaterial();
        const auto rim = material.rim;

        // Fixed in dial coordinates, not in arc or endpoint coordinates.
        const juce::ColourGradient coreGradient(
            material.coreTop, centre.translated(0.0f, -outerRadius),
            material.coreBottom, centre.translated(0.0f, outerRadius), false);

        // The Fresnel is now an opacity profile over the vertical core.
        // Keep the rim RGB even at zero alpha to avoid muddy interpolation.
        const auto transparentRim = rim.withAlpha(0.0f);
        const auto fresnelColour = [&](float u)
        {
            const auto normalZ = std::sqrt(
                juce::jmax(0.0f, 1.0f - u * u));

            return rim.withAlpha(
                rimStrength * std::pow(1.0f - normalZ, rimPower));
        };

        juce::ColourGradient ringGradient(rim, centre, rim,
                                          centre.translated(outerRadius, 0.0f), true);
        ringGradient.addColour((radius - halfWidth) / outerRadius, rim);
        ringGradient.addColour(radius / outerRadius, transparentRim);

        juce::ColourGradient capGradient(transparentRim, centre, rim,
                                         centre.translated(halfWidth, 0.0f), true);
        for (int i = 1; i < gradientSteps; ++i)
        {
            const auto u = static_cast<float>(i) / gradientSteps;
            const auto colour = fresnelColour(u);
            ringGradient.addColour((radius - halfWidth * u) / outerRadius, colour);
            ringGradient.addColour((radius + halfWidth * u) / outerRadius, colour);
            capGradient.addColour(u, colour);
        }

        const auto endAngle = pi + tau * amount;
        if (amount >= 1.0f || endAngle >= pi + tau)
        {
            g.setGradientFill(coreGradient);
            g.drawEllipse(disc, thickness);
            g.setGradientFill(ringGradient);
            g.drawEllipse(disc, thickness);
            return;
        }

        const auto pointOnRing = [&](float angle)
        {
            return centre.translated(radius * std::sin(angle), -radius * std::cos(angle));
        };
        const auto setCapGradient = [&](juce::Point<float> capCentre)
        {
            capGradient.point1 = capCentre;
            capGradient.point2 = capCentre.translated(halfWidth, 0.0f);
            g.setGradientFill(capGradient);
        };

        if ((endAngle - pi) * radius < 0.01f)
        {
            const auto origin = pointOnRing(pi);
            g.setGradientFill(coreGradient);
            g.fillEllipse(origin.x - halfWidth, origin.y - halfWidth, thickness, thickness);
            setCapGradient(origin);
            g.fillEllipse(origin.x - halfWidth, origin.y - halfWidth, thickness, thickness);
            return;
        }

        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, pi, endAngle, true);

        // Underpaint the entire rounded stroke with the same vertical gradient.
        // The body and caps need only supply their local Fresnel opacity.
        g.setGradientFill(coreGradient);
        g.strokePath(arc, juce::PathStrokeType(thickness,
                     juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto makeCap = [&](float angle, bool isStart)
        {
            const auto capCentre = pointOnRing(angle);
            juce::Path cap;
            cap.addCentredArc(capCentre.x, capCentre.y, halfWidth, halfWidth, 0.0f,
                              isStart ? angle - pi : angle,
                              isStart ? angle : angle + pi, true);
            cap.closeSubPath();
            return cap;
        };

        const auto startCap = makeCap(pi, true);
        const auto endCap = makeCap(endAngle, false);
        const auto gapAngle = pi + tau - endAngle;
        const auto capReach = std::asin(halfWidth / radius);
        const bool capsMayOverlap = gapAngle < 2.0f * capReach;

        // A translucent highlight cannot simply overpaint another highlight.
        // Near a full revolution, reserve the moving cap's area for its own
        // Fresnel profile, so the overlapping highlights do not add together.
        juce::Path outsideEndCap;
        if (capsMayOverlap)
        {
            outsideEndCap.addRectangle(disc.expanded(halfWidth + 1.0f));
            outsideEndCap.addPath(endCap);
            outsideEndCap.setUsingNonZeroWinding(false);
        }

        {
            juce::Graphics::ScopedSaveState save(g);
            if (capsMayOverlap)
                g.reduceClipRegion(outsideEndCap);
            g.setGradientFill(ringGradient);
            g.strokePath(arc, juce::PathStrokeType(thickness,
                         juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }

        {
            juce::Graphics::ScopedSaveState save(g);
            if (gapAngle < capReach)
            {
                juce::Path gap;
                gap.addPieSegment(disc.expanded(halfWidth + 1.0f), endAngle, pi + tau, 0.0f);
                g.reduceClipRegion(gap);
            }
            if (capsMayOverlap)
                g.reduceClipRegion(outsideEndCap);
            setCapGradient(pointOnRing(pi));
            g.fillPath(startCap);
        }

        setCapGradient(pointOnRing(endAngle));
        g.fillPath(endCap);
    }

    void drawVertical(juce::Graphics& g, const Geometry& geometry, float amount)
    {
        const auto shapeBounds = geometry.bounds;
        const auto thickness = geometry.thickness;
        const auto radius = shapeBounds.getHeight() * 0.5f;
        juce::Path stadium;
        stadium.addRoundedRectangle(shapeBounds, radius);
        g.setColour(colours::plot);
        g.fillPath(stadium);
        g.setColour(colours::track);
        g.strokePath(stadium, juce::PathStrokeType(thickness));

        if (amount > 0.0f)
        {
            juce::Graphics::ScopedSaveState save(g);
            // Clip the stroke, not the interior. Include both halves of the stroke.
            const auto outer = shapeBounds.expanded(thickness * 0.5f);
            if (amount < 1.0f)
            {
                juce::Path clip;
                clip.addRectangle(outer.withTrimmedTop(outer.getHeight() * (1.0f - amount)));
                g.reduceClipRegion(clip);
            }
            g.setColour(style.accent);
            g.strokePath(stadium, juce::PathStrokeType(thickness));
        }
        if (hasKeyboardFocus(false))
        {
            g.setColour(colours::text.withAlpha(0.8f));
            g.drawRoundedRectangle(shapeBounds.reduced(thickness),
                                   juce::jmax(0.0f, radius - thickness), 1.0f);
        }
    }

    double getUserMaximum() const
    {
        return juce::jlimit(getMinimum(), getMaximum(), userMaximum.value_or(getMaximum()));
    }

    Readout getReadout() const
    {
        const auto value = getDisplayedValue();
        return readoutFormatter ? readoutFormatter(value) : Readout { value, style.units, style.accent };
    }

    static juce::String formatReadout(const Readout& readout, int decimalPlaces, bool trimZeros)
    {
        auto text = juce::String(readout.value, decimalPlaces);
        if (trimZeros)
            text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");

        if (text.startsWithChar('-') && text.getDoubleValue() == 0.0)
            text = text.substring(1);
        if (readout.showPositiveSign && text.getDoubleValue() > 0.0)
            text = "+" + text;
        return text;
    }

    juce::String getDisplayText(bool held = false) const
    {
        auto readout = getReadout();

        if (held)
        {
            readout.value = getDisplayedValue();
            readout.units = style.units;
            readout.showPositiveSign = false;
        }

        const auto text = formatReadout(readout, held ? 2 : 1, !held);
        return held ? text : text + readout.units;
    }

    struct StackedReadout
    {
        juce::Path primary, secondary;
    };

    static constexpr float secondaryReadoutFontScale = 0.52f;
    static constexpr float secondaryReadoutOpacity = 0.55f;
    static constexpr float secondaryReadoutGap = 0.20f; // Fraction of the primary font height.

    std::optional<StackedReadout> getStackedReadout(const Geometry& geometry,
                                                   const Readout& readout) const
    {
        // Only show the underlying value when the idle readout uses another
        // unit. During a drag, or when the mapped unit already matches, a
        // second line would duplicate the primary value.
        if (style.shape != Shape::vertical || !readoutFormatter || dragChangedValue
            || readout.units.trim() == style.units.trim()
            || geometry.valueBounds.isEmpty() || geometry.fontHeight <= 0.0f)
            return std::nullopt;

        const auto bounds = geometry.valueBounds;
        const auto makePath = [&](const juce::String& text, float fontHeight)
        {
            juce::GlyphArrangement glyphs;
            glyphs.addFittedText(fonts.make(fontHeight), text,
                                 bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                                 juce::Justification::centred, 1, 0.6f);
            juce::Path path;
            glyphs.createPath(path);
            return path;
        };

        const Readout raw { getDisplayedValue(), style.units, colours::text };
        StackedReadout stacked {
            makePath(formatReadout(readout, 1, true) + readout.units, geometry.fontHeight),
            makePath(formatReadout(raw, 1, true) + raw.units,
                     geometry.fontHeight * secondaryReadoutFontScale)
        };
        if (stacked.primary.isEmpty() || stacked.secondary.isEmpty()) return std::nullopt;

        auto primaryBounds = stacked.primary.getBounds();
        auto secondaryBounds = stacked.secondary.getBounds();
        auto gap = geometry.fontHeight * secondaryReadoutGap;
        const auto totalHeight = primaryBounds.getHeight() + gap + secondaryBounds.getHeight();
        const auto totalWidth = juce::jmax(primaryBounds.getWidth(), secondaryBounds.getWidth());
        if (totalHeight <= 0.0f || totalWidth <= 0.0f) return std::nullopt;

        // Preserve the relative sizes if the combined readout needs to shrink.
        const auto fit = juce::jmin(1.0f, bounds.getHeight() / totalHeight,
                                   bounds.getWidth() / totalWidth);
        if (fit < 1.0f)
        {
            const auto scale = juce::AffineTransform::scale(fit);
            stacked.primary.applyTransform(scale);
            stacked.secondary.applyTransform(scale);
            primaryBounds = stacked.primary.getBounds();
            secondaryBounds = stacked.secondary.getBounds();
            gap *= fit;
        }

        // Centre the visible glyph outlines, not their font line boxes. This
        // keeps the two lines visually centred as a single block on the face.
        const auto top = bounds.getCentreY()
            - (primaryBounds.getHeight() + gap + secondaryBounds.getHeight()) * 0.5f;
        stacked.primary.applyTransform(juce::AffineTransform::translation(
            bounds.getCentreX() - primaryBounds.getCentreX(), top - primaryBounds.getY()));
        stacked.secondary.applyTransform(juce::AffineTransform::translation(
            bounds.getCentreX() - secondaryBounds.getCentreX(),
            top + primaryBounds.getHeight() + gap - secondaryBounds.getY()));
        return stacked;
    }

    bool isOverValue(juce::Point<float> position)
    {
        const auto geometry = getGeometry();
        if (!geometry.valueBounds.contains(position)) return false;
        if (const auto stacked = getStackedReadout(geometry, getReadout()))
        {
            const auto textWidth = juce::jmax(stacked->primary.getBounds().getWidth(),
                                             stacked->secondary.getBounds().getWidth());
            const auto width = juce::jmin(geometry.valueBounds.getWidth(), juce::jmax(32.0f, textWidth + 8.0f));
            return geometry.valueBounds.withSizeKeepingCentre(width, geometry.valueBounds.getHeight()).contains(position);
        }
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(fonts.make(geometry.fontHeight), getDisplayText(), 0.0f, 0.0f);
        const auto textWidth = glyphs.getBoundingBox(0, -1, true).getWidth();
        const auto width = juce::jmin(geometry.valueBounds.getWidth(), juce::jmax(32.0f, textWidth + 8.0f));
        return geometry.valueBounds.withSizeKeepingCentre(width, geometry.valueBounds.getHeight()).contains(position);
    }

    void timerCallback() override
    {
        stopTimer();
        if (isEnabled() && isShowing() && hasKeyboardFocus(false) && !activeSource)
            beginEditing();
    }

    void beginEditing()
    {
        if (editor.isVisible() || !isEnabled()) return;
        if (readoutFormatter)
        {
            const auto readout = getReadout();
            // Include the active unit so the user can edit either domain explicitly.
            initialEditText = juce::String(getDisplayedValue(), 3) + style.units;
            editor.setColour(juce::TextEditor::textColourId, readout.colour);
            editor.setColour(juce::TextEditor::focusedOutlineColourId, readout.colour);
        }
        else
            initialEditText = juce::String(getDisplayedValue(), 3);
        editor.setText(initialEditText, false);
        editor.setVisible(true);
        editor.toFront(false);
        editor.grabKeyboardFocus();
        editor.selectAll();
        repaint();
    }

    void finishEditing(bool commit, bool restoreFocus)
    {
        if (!editor.isVisible()) return;
        const auto text = editor.getText().trim();
        editor.setVisible(false); // Prevent recursive focus-loss commits.
        // Opening/closing the rounded readout must not quantise the actual parameter.
        if (commit && isEnabled() && text != initialEditText)
        {
            if (const auto value = parseReadout(text))
                applyUserValue(*value);
        }
        if (restoreFocus && isEnabled() && isShowing()) grabKeyboardFocus();
        repaint();
    }

    std::optional<double> parseReadout(const juce::String& text) const
    {
        if (!readoutParser)
            return isValidNumber(text) ? std::optional<double>{ text.getDoubleValue() } : std::nullopt;

        // Extract the numeric prefix, then let the mapping validate the unit.
        int end = 0;
        while (end < text.length())
        {
            const auto c = text[end];
            if (!((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-')) break;
            ++end;
        }
        const auto number = text.substring(0, end);
        if (!isValidNumber(number)) return std::nullopt;
        return readoutParser(number.getDoubleValue(), text.substring(end).trim());
    }

    static bool isValidNumber(const juce::String& text)
    {
        bool digit = false, dot = false;
        for (int i = 0; i < text.length(); ++i)
        {
            const auto c = text[i];
            if (c >= '0' && c <= '9') digit = true;
            else if (c == '.' && !dot) dot = true;
            else if ((c == '+' || c == '-') && i == 0) {}
            else return false;
        }
        return digit && std::isfinite(text.getDoubleValue());
    }

    void applyUserValue(double value)
    {
        const ScopedDragNotification gesture(*this);
        setValue(juce::jlimit(getMinimum(), getUserMaximum(), value), juce::sendNotificationSync);
    }

    void cancelInteraction()
    {
        stopTimer();
        dragChangedValue = false;
        activeSource.reset();
        drag.reset();
        finishEditing(false, false);
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }

    int labelHeight() const { return style.shape == Shape::radial ? 44 : 24; }
    static constexpr double dragDistance = 240.0;
    const Fonts& fonts;
    juce::String title;
    Style style;
    juce::TextEditor editor;
    juce::String initialEditText;
    ReadoutFormatter readoutFormatter;
    ReadoutParser readoutParser;
    std::optional<double> userMaximum, displayOverride;
    std::optional<juce::MouseInputSource> activeSource;
    std::optional<ScopedDragNotification> drag;
    juce::Point<float> lastPosition;
    double dragAmount = 0.0;
    bool pressedValue = false;
    bool dragChangedValue = false;
};
}
