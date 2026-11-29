#pragma once

#include "UiCommon.h"
#include <optional>
#include <utility>

namespace loudness::ui
{
class ValueDial : public juce::Slider, private juce::Timer
{
public:
    enum class Shape { radial, vertical };

    struct Style
    {
        Shape shape = Shape::radial;
        juce::Colour accent = colours::neutral;
        juce::String units;
        int decimalPlaces = 0;
    };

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

    void paint(juce::Graphics& g) override
    {
        g.setColour(colours::text);
        g.setFont(fonts.make(style.shape == Shape::radial ? 21.0f : 15.0f));
        g.drawFittedText(title, getLocalBounds().removeFromTop(labelHeight()),
                         juce::Justification::centred, 1);
        const auto geometry = getGeometry();
        if (geometry.bounds.isEmpty()) return;
        const auto amount = static_cast<float>(juce::jlimit(0.0, 1.0,
                                                valueToProportionOfLength(getDisplayedValue())));
        if (style.shape == Shape::radial)
            drawRadial(g, geometry, amount);
        else
            drawVertical(g, geometry, amount);

        if (!editor.isVisible())
        {
            g.setColour(style.accent);
            g.setFont(fonts.make(geometry.fontHeight));
            g.drawFittedText(getDisplayText(activeSource.has_value()), geometry.valueBounds.toNearestInt(),
                             juce::Justification::centred, 1, 0.6f);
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
        setValue(juce::jmin(proportionOfLengthToValue(dragAmount), getUserMaximum()),
                 juce::sendNotificationSync);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!activeSource || *activeSource != e.source) return;
        const bool wasDragged = drag.has_value() || e.mouseWasDraggedSinceMouseDown();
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
        auto bounds = available.reduced(6.0f);
        if (bounds.isEmpty()) return {};
        const bool radial = style.shape == Shape::radial;
        const auto aspect = radial ? 1.0f : 1.2f;
        auto height = juce::jmin(bounds.getHeight(), bounds.getWidth() / aspect);
        if (radial)
        {
            // Reserve the requested glow width instead of squeezing its gradient
            // into the leftover margin. Keep one logical pixel of clearance.
            const auto availableDiameter = juce::jmin(available.getWidth(), available.getHeight()) - 2.0f;
            const auto glowScale = 1.0f + 2.0f * radialStrokeRatio * (faceOverhang + insetGlowWidth);
            height = juce::jmin(height, availableDiameter / glowScale);
        }
        const auto thickness = height * radialStrokeRatio;
        auto shape = bounds.withSizeKeepingCentre(height * aspect, height).reduced(thickness * 0.5f);
        const auto fontHeight = height * (radial ? 0.18f : 0.29f);
        auto value = shape.withSizeKeepingCentre(juce::jmax(1.0f, shape.getWidth() - 2.0f * (thickness + 3.0f)),
                                                 juce::jmin(shape.getHeight(), fontHeight * 1.4f));
        return { shape, value, thickness, fontHeight };
    }

    static constexpr float radialStrokeRatio = 0.065f;
    static constexpr float faceOverhang = 0.5f; // Beyond the ring, in stroke widths.
    static constexpr float insetGlowWidth = 1.35f; // Visible falloff, in stroke widths.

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

    void drawRadialInsetGlow(juce::Graphics& g, juce::Rectangle<float> disc,
                             float thickness, float amount)
    {
        constexpr auto pi = juce::MathConstants<float>::pi;
        constexpr auto tau = juce::MathConstants<float>::twoPi;
        constexpr float insetNeutralOpacity = 0.16f;
        constexpr float insetAccentOpacity = 0.48f;
        constexpr float insetAccentSaturation = 0.85f;
        constexpr float insetAngularSpread = 6.0f; // Full transition length, in glow widths.
        constexpr int angularSteps = 48;
        constexpr int radialSteps = 32;

        const auto centre = disc.getCentre();
        const auto lip = disc.expanded(thickness * (0.5f + faceOverhang));
        const auto lipRadius = lip.getWidth() * 0.5f;
        const auto glowWidth = thickness * insetGlowWidth;
        if (lipRadius <= 0.0f || glowWidth <= 0.0f) return;
        const auto reach = lipRadius + glowWidth;
        const auto glowBounds = lip.expanded(glowWidth);
        const auto innerProportion = juce::jmax(0.0f, lipRadius - thickness * 0.25f) / reach;

        // Preserve the steep initial falloff and the gentler tail. All layers
        // share the same radial coordinates, even around the moving endpoint.
        const auto falloff = [](float t)
        {
            t = juce::jlimit(0.0f, 1.0f, t);
            // Drop off more quickly near the ring, then soften into a short tail.
            // This keeps the glow intense at the inset edge without leaving a hard outer rim.
            const auto fast = std::exp(-5.5f * t);
            const auto tail = std::pow(1.0f - t, 1.7f);
            return fast * tail;
        };

        // Nested sectors are composited over each other. Solve source-over
        // alpha for the increment from previousWeight to nextWeight so that
        // overlapping sectors do not accidentally amplify the illumination.
        const auto makeGlow = [&](juce::Colour colour, float opacity,
                                  float previousWeight, float nextWeight)
        {
            const auto colourAt = [&](float t)
            {
                const auto alpha = juce::jlimit(0.0f, 0.999f, opacity * falloff(t));
                return colour.withAlpha(juce::jlimit(0.0f, 1.0f,
                    alpha * (nextWeight - previousWeight) / (1.0f - alpha * previousWeight)));
            };
            juce::ColourGradient gradient(colourAt(0.0f), centre, colourAt(1.0f),
                                          centre.translated(reach, 0.0f), true);
            gradient.addColour(lipRadius / reach, colourAt(0.0f));
            // Use many evenly spaced radial stops so the glow fades smoothly,
            // especially in the outer tail where banding is most obvious.
            for (int step = 1; step < radialSteps; ++step)
            {
                const auto t = static_cast<float>(step) / radialSteps;
                gradient.addColour((lipRadius + glowWidth * t) / reach, colourAt(t));
            }
            gradient.addColour(1.0f, colourAt(1.0f));
            return gradient;
        };

        g.setGradientFill(makeGlow(juce::Colours::white, insetNeutralOpacity, 0.0f, 1.0f));
        g.fillEllipse(glowBounds);
        if (amount <= 0.0f) return;

        const auto accent = style.accent
            .withSaturation(style.accent == colours::neutral
                ? style.accent.getSaturation() : insetAccentSaturation)
            .withBrightness(1.0f);
        if (amount >= 1.0f)
        {
            g.setGradientFill(makeGlow(accent, insetAccentOpacity, 0.0f, 1.0f));
            g.fillEllipse(glowBounds);
            return;
        }

        const auto halfSweep = pi * amount;
        const auto arcCentre = pi + halfSweep;
        const auto spread = juce::jlimit(0.001f, pi * 0.5f,
                                         glowWidth * insetAngularSpread * 0.5f / lipRadius);

        // Integrate a triangular angular kernel over the lit arc, wrapping
        // around the circle. This softens BOTH sides of each endpoint and
        // naturally handles tiny arcs and nearly closed gaps without seams.
        const auto kernelCDF = [spread](float x)
        {
            const auto u = juce::jlimit(-1.0f, 1.0f, x / spread);
            if (u < 0.0f) return 0.5f * (u + 1.0f) * (u + 1.0f);
            return 1.0f - 0.5f * (1.0f - u) * (1.0f - u);
        };
        const auto coverage = [&](float distance)
        {
            float weight = 0.0f;
            for (int turn = -1; turn <= 1; ++turn)
            {
                const auto offset = turn * tau - distance;
                weight += kernelCDF(halfSweep + offset) - kernelCDF(-halfSweep + offset);
            }
            return juce::jlimit(0.0f, 1.0f, weight);
        };

        // Coverage is symmetric and monotonically decreases away from the arc
        // centre. Its minimum is a uniform layer; the rest is approximated by
        // nested, antialiased annular sectors, not independent cap gradients.
        const auto minimum = coverage(pi);
        const auto maximum = coverage(0.0f);
        if (minimum > 0.0f)
        {
            g.setGradientFill(makeGlow(accent, insetAccentOpacity, 0.0f, minimum));
            g.fillEllipse(glowBounds);
        }
        const auto range = maximum - minimum;
        if (range <= 0.0001f) return;
        const auto steps = juce::jmax(1, static_cast<int>(std::ceil(range * angularSteps)));
        auto previousWeight = minimum;
        auto searchLimit = pi;
        for (int i = 0; i < steps; ++i)
        {
            const auto nextWeight = minimum + range * (i + 1) / steps;
            const auto threshold = (previousWeight + nextWeight) * 0.5f;
            auto low = 0.0f;
            auto high = searchLimit;
            for (int iteration = 0; iteration < 16; ++iteration)
            {
                const auto mid = (low + high) * 0.5f;
                if (coverage(mid) >= threshold) low = mid;
                else high = mid;
            }
            searchLimit = (low + high) * 0.5f;
            if (searchLimit <= 0.0f) break;

            juce::Path sector;
            sector.addPieSegment(glowBounds, arcCentre - searchLimit,
                                  arcCentre + searchLimit, innerProportion);
            g.setGradientFill(makeGlow(accent, insetAccentOpacity, previousWeight, nextWeight));
            g.fillPath(sector);
            previousWeight = nextWeight;
        }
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

    void drawRadialProgress(juce::Graphics& g, juce::Rectangle<float> disc,
                            float thickness, float amount)
    {
        constexpr auto pi = juce::MathConstants<float>::pi;
        constexpr auto tau = juce::MathConstants<float>::twoPi;
        constexpr int gradientSteps = 16;

        constexpr float coreSaturation = 1.0f;
        constexpr float coreTopBrightness = 0.95f;
        constexpr float coreBottomBrightness = 0.75f;

        constexpr float rimSaturation = 0.65f;
        constexpr float rimBrightness = 1.0f;
        constexpr float rimStrength = 1.0f;
        constexpr float rimPower = 1.25f;

        const auto centre = disc.getCentre();
        const auto radius = disc.getWidth() * 0.5f;
        const auto halfWidth = thickness * 0.5f;
        const auto outerRadius = radius + halfWidth;
        if (halfWidth <= 0.0f || radius <= halfWidth || amount <= 0.0f) return;

        const auto core = style.accent.withSaturation(juce::jmap(
            style.accent == colours::neutral ? 0.0f : coreSaturation,
            style.accent.getSaturation(), 1.0f));

        const auto rim = style.accent
            .withSaturation(style.accent == colours::neutral
                ? style.accent.getSaturation()
                : rimSaturation)
            .withBrightness(rimBrightness);

        // Fixed in dial coordinates, not in arc or endpoint coordinates.
        const juce::ColourGradient coreGradient(
            core.withBrightness(coreTopBrightness), centre.translated(0.0f, -outerRadius),
            core.withBrightness(coreBottomBrightness), centre.translated(0.0f, outerRadius), false);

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

    juce::String getDisplayText(bool held = false) const
    {
        const auto decimalPlaces = held ? 2 : 1;
        auto text = juce::String(getDisplayedValue(), decimalPlaces);

        if (!held)
            text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");

        if (text.startsWithChar('-') && text.getDoubleValue() == 0.0)
            text = text.substring(1);

        return held ? text : text + style.units;
    }

    bool isOverValue(juce::Point<float> position)
    {
        const auto geometry = getGeometry();
        if (!geometry.valueBounds.contains(position)) return false;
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
        if (commit && isEnabled() && text != initialEditText && isValidNumber(text))
            applyUserValue(text.getDoubleValue());
        if (restoreFocus && isEnabled() && isShowing()) grabKeyboardFocus();
        repaint();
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
        activeSource.reset();
        drag.reset();
        finishEditing(false, false);
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }

    int labelHeight() const { return style.shape == Shape::radial ? 28 : 24; }
    static constexpr double dragDistance = 240.0;
    const Fonts& fonts;
    juce::String title;
    Style style;
    juce::TextEditor editor;
    juce::String initialEditText;
    std::optional<double> userMaximum, displayOverride;
    std::optional<juce::MouseInputSource> activeSource;
    std::optional<ScopedDragNotification> drag;
    juce::Point<float> lastPosition;
    double dragAmount = 0.0;
    bool pressedValue = false;
};
}
