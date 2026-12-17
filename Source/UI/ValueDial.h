#pragma once

#include "GroupBase.h"
#include "RadialArc.h"
#include <array>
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
        const char* unit = nullptr;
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

    GroupBase::HeaderButton& addHeaderButton(GroupBase::ButtonStyle buttonStyle)
    {
        jassert(style.shape == Shape::radial && headerButton == nullptr);
        headerButton = std::make_unique<GroupBase::HeaderButton>(std::move(buttonStyle), fonts);
        addAndMakeVisible(*headerButton);
        resized();
        return *headerButton;
    }

    // The two child sliders retain their own focus, gestures, editors and parameter bindings.
    void enableSplitOption(const char* upperName, juce::Colour upperAccent,
                           const char* lowerName, juce::Colour lowerAccent)
    {
        jassert(style.shape == Shape::radial && headerButton == nullptr);
        const auto makeHalf = [&](const char* name, juce::Colour colour, bool top)
        {
            auto material = style;
            material.accent = colour;
            auto half = std::make_unique<ValueDial>(fonts, name, material);
            half->splitOwner = this;
            half->upperHalf = top;
            addChildComponent(*half);
            return half;
        };
        upper = makeHalf(upperName, upperAccent, true);
        lower = makeHalf(lowerName, lowerAccent, false);
        addHeaderButton({ trControl(text::splitControl, title), icons::splitDirections(false),
            GroupBase::ButtonMode::latching, false, colours::neutral })
            .setActiveIcon(icons::splitDirections(true));
    }

    ValueDial& half(bool top) { return *(top ? upper : lower); }
    GroupBase::HeaderButton& getSplitButton() { return *headerButton; }

    void setSplit(bool active)
    {
        if (!upper) return;
        headerButton->setToggleState(active, juce::dontSendNotification);
        if (split == active) return;
        cancelInteraction();
        upper->endInteraction();
        lower->endInteraction();
        split = active;
        setWantsKeyboardFocus(!active);
        upper->setVisible(active);
        lower->setVisible(active);
        setInterceptsMouseClicks(!active, true);
        resized();
        repaint();
    }

    void setReadoutMapping(ReadoutFormatter formatter, ReadoutParser parser)
    {
        readoutFormatter = std::move(formatter);
        readoutParser = std::move(parser);
        editor.setInputRestrictions(32);
        editor.setKeyboardType(juce::TextInputTarget::textKeyboard);
        repaint();
    }

    ValueDial(const Fonts& fontsToUse, const char* titleToUse, Style styleToUse)
        : fonts(fontsToUse), titleKey(titleToUse),
          style(std::move(styleToUse))
    {
        refreshLanguage();
        setSliderStyle(juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        setNumDecimalPlacesToDisplay(style.decimalPlaces);
        setWantsKeyboardFocus(true);
        setScrollWheelEnabled(false);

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

    void refreshLanguage()
    {
        title = tr(titleKey);
        if (style.unit != nullptr)
        {
            const juce::String symbol(style.unit);
            unitSuffix = (symbol == "%" ? juce::String{} : juce::String(" ")) + trUnit(style.unit);
            setTextValueSuffix(unitSuffix);
        }
        setName(title);
        setTitle(title);
        editor.setName(trControl(text::controlValue, title));
        editor.setTitle(editor.getName());
        if (upper)
        {
            upper->refreshLanguage();
            lower->refreshLanguage();
            headerButton->setCaption(trControl(text::splitControl, title));
        }
        else if (headerButton)
            headerButton->refreshLanguage();
        repaint();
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
    std::function<void(double)> onUserValueChange;

    // Keep the existing binding API; ValueDial is now itself the native Slider.
    juce::Slider& getSlider() { return *this; }
    const juce::Slider& getSlider() const { return *this; }

    // Keep the visible scale and stepped adjustments inside the text-entry range.
    void setDragRange(double minimum, double maximum)
    {
        dragRange.emplace(minimum, maximum);
        repaint();
    }

    // A constraint on user interaction and presentation, not on the host's range.
    // The host may retain a requested value above this maximum.
    void setUserMaximum(std::optional<double> maximum)
    {
        if (userMaximum == maximum) return;
        userMaximum = maximum;
        if (activeSource)
            dragAmount = juce::jmin(dragAmount, dragProportion(getUserMaximum()));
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

    bool hasShadow() const { return isVisible(); }

    void releaseDecorations()
    {
        glowCache = {};
        stadiumMaterial = {};
        stadiumActiveStrip = {};
        radialShadowFadeMask() = {};
        if (headerButton) headerButton->releaseDecorations();
    }

    // Called in dial-local coordinates. The group renders each part separately
    // so their alpha masks can be combined without accumulating darkness.
    void paintShadow(juce::Graphics& g, ShadowPart part = ShadowPart::all) const
    {
        if (!hasShadow()) return;
        if (part != ShadowPart::title)
        {
            const auto geometry = getGeometry();
            if (!geometry.bounds.isEmpty())
            {
                if (style.shape == Shape::radial)
                    drawRadialShadow(g, geometry.bounds, geometry.thickness);
                else
                    drawStadiumShadow(g, geometry.bounds, geometry.thickness);
            }
        }
        if (part != ShadowPart::dial)
            drawTitleShadow(g, headingFont(), title, getLocalBounds().removeFromTop(labelHeight()).toFloat());
    }

    void paint(juce::Graphics& g) override
    {
        const auto geometry = getGeometry();
        if (splitOwner != nullptr)
        {
            if (hasKeyboardFocus(true) || activeSource)
            {
                const auto face = geometry.bounds.reduced(geometry.thickness);
                const auto range = RadialArc::half(upperHalf, geometry.bounds.getWidth()*0.5f, geometry.thickness);
                const auto [start, end] = range.interval(1.0f);
                juce::Path selected;
                selected.addCentredArc(face.getCentreX(), face.getCentreY(), face.getWidth()*0.5f,
                                       face.getHeight()*0.5f, 0.0f, start, end, true);
                selected.closeSubPath();
                g.setColour(colours::text.withAlpha(0.8f));
                g.strokePath(selected, juce::PathStrokeType(1.0f));
            }
            if (!editor.isVisible()) drawRadialValueText(g, geometry);
            return;
        }
        if (!geometry.bounds.isEmpty())
        {
            const auto amount = static_cast<float>(juce::jlimit(0.0, 1.0, dragProportion(getDisplayedValue())));
            if (style.shape == Shape::radial)
                drawRadial(g, geometry, amount);
            else
                drawVertical(g, geometry, amount);
        }

        // The title shares the upper glow margin, but stays above the lighting.
        g.setColour(colours::text);
        g.setFont(headingFont());
        g.drawFittedText(title, getLocalBounds().removeFromTop(labelHeight()),
                         juce::Justification::centred, 1);
        if (geometry.bounds.isEmpty()) return;

        if (headerButton)
        {
            juce::Graphics::ScopedSaveState save(g);
            g.setOrigin(headerButton->getX(), headerButton->getY());
            headerButton->paintExteriorLighting(g);
        }
        if (!editor.isVisible() && !split)
        {
            if (style.shape == Shape::radial)
                drawRadialValueText(g, geometry);
            else
            {
                const auto readout = getReadout();
                if (const auto stacked = getStackedReadout(geometry, readout))
                {
                    g.setColour(colours::display(readout.colour));
                    g.fillPath(stacked->primary);
                    g.setColour(colours::text.withAlpha(secondaryReadoutOpacity));
                    g.fillPath(stacked->secondary);
                }
                else
                {
                    g.setColour(colours::display(readout.colour));
                    g.setFont(fonts.make(geometry.fontHeight, Fonts::Style::numeric));
                    g.drawFittedText(getDisplayText(dragChangedValue), geometry.valueBounds.toNearestInt(),
                                     juce::Justification::centred, 1, 0.6f);
                }
            }
        }
    }

    void resized() override
    {
        juce::Slider::resized();
        if (style.shape == Shape::vertical)
        {
            stadiumMaterial = juce::Image();
            stadiumActiveStrip = juce::Image();
        }
        const auto geometry = getGeometry();
        if (headerButton)
        {
            constexpr int size = 38;
            headerButton->setBounds(getWidth()-size-2, (labelHeight()-size)/2, size, size);
        }
        if (upper && lower)
        {
            const int middle = juce::jlimit(labelHeight(), std::max(labelHeight(), getHeight()),
                                            juce::roundToInt(geometry.bounds.getCentreY()));
            upper->setBounds(0, labelHeight(), getWidth(), middle-labelHeight());
            lower->setBounds(0, middle, getWidth(), std::max(0, getHeight()-middle));
            // A fractional change in face geometry need not change the integer child bounds.
            upper->resized();
            lower->resized();
        }
        editor.setBounds(geometry.valueBounds.toNearestInt());
        if (geometry.fontHeight > 0.0f)
            editor.setFont(fonts.make(geometry.fontHeight, Fonts::Style::numeric));
    }

    void mouseEnter(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseMove(const juce::MouseEvent& e) override
    {
        if (e.source.canHover())
            setMouseCursor(isEnabled() && !split ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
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
        dragAmount = dragProportion(getDisplayedValue());
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!activeSource || *activeSource != e.source || !isEnabled()) return;
        const auto previousValue = getDisplayedValue();
        if (!drag)
        {
            // Small movements are taps, not edits. The same rule applies to touch.
            if (e.position.getDistanceFrom(lastPosition) < 4.0f) return;
            drag.emplace(*this);
            setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            if (dragRange && (previousValue < dragRange->start || previousValue > dragRange->end))
            {
                dragAmount = dragProportion(previousValue);
                lastPosition = e.position;
            }
        }
        const auto sensitivity = e.mods.isShiftDown() ? 0.1 : 1.0;
        dragAmount = juce::jlimit(0.0, dragProportion(getUserMaximum()), dragAmount
                    + (lastPosition.y - e.position.y) * sensitivity / dragDistance);
        lastPosition = e.position;
        const auto value = dragRange ? dragRange->convertFrom0to1(dragAmount) : proportionOfLengthToValue(dragAmount);
        setUserValue(juce::jmin(value, getUserMaximum()));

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
        const auto minimum = dragRange ? dragRange->start : getMinimum();
        const auto maximum = dragRange ? dragRange->end : getMaximum();
        if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        {
            stopTimer();
            applyUserValue(code == juce::KeyPress::homeKey ? minimum : maximum);
            return true;
        }
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey
            || code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey)
        {
            stopTimer();
            const auto direction = code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey ? 1.0 : -1.0;
            const auto step = getInterval() > 0.0 ? getInterval()
                : (maximum - minimum) * (key.getModifiers().isShiftDown() ? 0.001 : 0.01);
            applyUserValue(juce::jlimit(minimum, maximum, getDisplayedValue() + direction * step));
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
        if (splitOwner != nullptr)
        {
            auto result = splitOwner->getGeometry();
            result.bounds = result.bounds.translated(-static_cast<float>(getX()), -static_cast<float>(getY()));
            result.fontHeight *= 0.87f;
            result.valueBounds = result.valueBounds.withHeight(result.fontHeight*1.4f);
            result.valueBounds.setCentre(result.bounds.getCentre().translated(0.0f,
                result.bounds.getHeight()*(upperHalf ? -0.20f : 0.20f)));
            return result;
        }
        const auto available = getLocalBounds().withTrimmedTop(labelHeight()).toFloat();
        const bool simple = UiPreferences::simpleGui();
        const float radialSideInset = simple ? 2.0f : 4.0f;
        constexpr float radialTopInset = 2.0f;
        const float radialBottomInset = simple ? 3.0f : 12.0f;
        const float stadiumSideInset = simple ? 3.0f : 6.0f;
        constexpr float stadiumTopInset = 2.0f;
        const float stadiumBottomInset = simple ? 3.0f : 6.0f;
        auto bounds = style.shape == Shape::radial
            ? available.withTrimmedTop(radialTopInset)
                       .withTrimmedBottom(radialBottomInset)
                       .reduced(radialSideInset, 0.0f)
            : available.withTrimmedTop(stadiumTopInset)
                       .withTrimmedBottom(stadiumBottomInset)
                       .reduced(stadiumSideInset, 0.0f);
        if (bounds.isEmpty()) return {};
        const bool radial = style.shape == Shape::radial;
        const auto aspect = radial ? 1.0f : 1.35f;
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
                * (faceOverhang + (simple ? 0.0f : insetGlowWidth));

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
        const bool simple = useFlatRendering(*this);
        const auto face = [&]
        {
            if (!simple) { drawRadialFace(g, disc, thickness); return; }
            g.setColour(colours::display(colours::plot));
            g.fillEllipse(disc.expanded(thickness));
        };
        if (split)
        {
            const auto high = RadialArc::half(true, disc.getWidth()*0.5f, thickness);
            const auto low = RadialArc::half(false, disc.getWidth()*0.5f, thickness);
            const auto progress = [](ValueDial& d) { return static_cast<float>(d.valueToProportionOfLength(d.getDisplayedValue())); };
            const float a = progress(*upper), b = progress(*lower);
            if (!simple) drawRadialInsetGlow(g, disc, thickness, high, a, low, b);
            face();
            const auto drawHalf = [&](ValueDial& dial, RadialArc arc, float value)
            {
                const auto [start, end] = arc.interval(1.0f);
                juce::Path track;
                track.addCentredArc(disc.getCentreX(), disc.getCentreY(), disc.getWidth()*0.5f,
                                    disc.getHeight()*0.5f, 0.0f, start, end, true);
                g.setColour(colours::display(colours::track));
                g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved,
                                                         juce::PathStrokeType::rounded));
                dial.drawRadialProgress(g, disc, thickness, value, arc);
            };
            drawHalf(*upper, high, a);
            drawHalf(*lower, low, b);
            return;
        }
        if (!simple) drawRadialInsetGlow(g, disc, thickness, {}, amount, {}, 0.0f);
        face();
        g.setColour(colours::display(colours::track));
        if (simple)
        {
            juce::Path track;
            track.addEllipse(disc);
            g.strokePath(track, juce::PathStrokeType(thickness));
        }
        else g.drawEllipse(disc, thickness);
        if (amount > 0.0f) drawRadialProgress(g, disc, thickness, amount, {});

        if (hasKeyboardFocus(false))
        {
            g.setColour(colours::text.withAlpha(0.8f));
            g.drawEllipse(disc.reduced(thickness), 1.0f);
        }
    }


    juce::Font headingFont() const
    {
        const bool simple = UiPreferences::simpleGui();
        return fonts.make(style.shape == Shape::radial ? (simple ? 24.0f : 21.0f) : (simple ? 18.0f : 15.0f));
    }

    static juce::Image& radialShadowFadeMask()
    {
        static juce::Image mask;
        return mask;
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
        auto& verticalMask = radialShadowFadeMask();
        if (!verticalMask.isValid()) verticalMask = []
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
                             float thickness, RadialArc first, float amount, RadialArc second, float otherAmount)
    {
        constexpr auto pi = juce::MathConstants<float>::pi;
        constexpr auto tau = juce::MathConstants<float>::twoPi;
        constexpr float insetNeutralOpacity = 0.16f;
        constexpr float insetAccentOpacity = 0.48f;
        constexpr float insetAccentSaturation = 0.85f;
        constexpr float insetAngularSpread = 6.0f; // Full transition length, in glow widths.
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

        if (glowCache.isValid() && glowCache.getWidth() == size && glowKey == std::array<float, 4>{
                amount, otherAmount, split ? 1.0f : 0.0f, thickness })
        {
            g.setOpacity(1.0f);
            g.drawImage(glowCache, glowBounds);
            return;
        }
        glowKey = { amount, otherAmount, split ? 1.0f : 0.0f, thickness };
        const auto glowColour = [&](juce::Colour c)
        {
            return c.withSaturation(c == colours::neutral ? c.getSaturation() : insetAccentSaturation).withBrightness(1.0f);
        };
        const auto one = glowColour(split ? upper->style.accent : style.accent);
        const auto two = glowColour(split ? lower->style.accent : style.accent);
        const float cap = std::asin(juce::jlimit(0.0f, 1.0f, thickness/disc.getWidth()));
        const float spread = juce::jlimit(0.001f, pi*0.5f, glowWidth*insetAngularSpread*0.5f/lipRadius);
        // One angular table and one annulus for both colours, including both lateral gaps.
        constexpr int angles = 1024;
        std::array<std::array<float, 2>, angles+1> coverage;
        for (int i=0; i<angles; ++i)
        {
            const float angle = i*tau/angles-pi;
            coverage[i] = { first.coverage(angle, amount, split ? cap : 0.0f, spread),
                            second.coverage(angle, otherAmount, cap, spread) };
        }
        coverage[angles] = coverage[0];

        // All dials use the same radial falloff, regardless of size or colour.
        static constexpr int falloffSamples = 256;
        static const auto falloff = []
        {
            constexpr float insetRadialDecay = 5.5f, insetTailPower = 1.7f;
            std::array<float, falloffSamples + 1> table;
            for (int i = 0; i <= falloffSamples; ++i)
            {
                const auto t = static_cast<float>(i) / falloffSamples;
                table[i] = std::exp(-insetRadialDecay * t) * std::pow(1.0f - t, insetTailPower);
            }
            return table;
        }();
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
                    const float phase = std::clamp((std::atan2(dx,-dy)+pi)*(angles/tau), 0.0f, static_cast<float>(angles));
                    const int index = std::min(angles-1, static_cast<int>(phase));
                    const float f = phase-index;
                    const float gain = radial*insetAccentOpacity;
                    const float c1 = gain*juce::jmap(f, coverage[index][0], coverage[index+1][0]);
                    const float c2 = gain*juce::jmap(f, coverage[index][1], coverage[index+1][1]);
                    const auto coloured = c1+c2;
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
                    pixel.setARGB(quantise(alpha), quantise(neutral + one.getFloatRed()*c1 + two.getFloatRed()*c2),
                                  quantise(neutral + one.getFloatGreen()*c1 + two.getFloatGreen()*c2), quantise(neutral + one.getFloatBlue()*c1 + two.getFloatBlue()*c2));
                    std::memcpy(row + x * bitmap.pixelStride, &pixel, sizeof(pixel));
                }
            }
        }

        g.setOpacity(1.0f);
        glowCache = glow;
        g.drawImage(glowCache, glowBounds);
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
        if (useFlatRendering(*this))
        {
            g.setColour(colours::display(getReadout().colour));
            g.setFont(fonts.make(geometry.fontHeight, Fonts::Style::numeric));
            g.drawFittedText(getDisplayText(dragChangedValue), bounds.toNearestInt(),
                             juce::Justification::centred, 1, 0.6f);
            return;
        }

        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(fonts.make(geometry.fontHeight, Fonts::Style::numeric), getDisplayText(dragChangedValue),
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
                            float thickness, float amount, RadialArc range)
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
        if (useFlatRendering(*this))
        {
            const auto [start, end] = range.interval(amount);
            juce::Path progress;
            progress.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, end, true);
            g.setColour(colours::display(style.accent));
            g.strokePath(progress, juce::PathStrokeType(thickness, juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
            return;
        }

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

        const auto [startAngle, endAngle] = range.interval(amount);
        if (range.sweep == tau && amount >= 1.0f)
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

        if ((endAngle - startAngle) * radius < 0.01f)
        {
            const auto origin = pointOnRing(startAngle);
            g.setGradientFill(coreGradient);
            g.fillEllipse(origin.x - halfWidth, origin.y - halfWidth, thickness, thickness);
            setCapGradient(origin);
            g.fillEllipse(origin.x - halfWidth, origin.y - halfWidth, thickness, thickness);
            return;
        }

        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);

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

        const auto startCap = makeCap(startAngle, true);
        const auto endCap = makeCap(endAngle, false);
        const auto gapAngle = startAngle + tau - endAngle;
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
                gap.addPieSegment(disc.expanded(halfWidth + 1.0f), endAngle, startAngle + tau, 0.0f);
                g.reduceClipRegion(gap);
            }
            if (capsMayOverlap)
                g.reduceClipRegion(outsideEndCap);
            setCapGradient(pointOnRing(startAngle));
            g.fillPath(startCap);
        }

        setCapGradient(pointOnRing(endAngle));
        g.fillPath(endCap);
    }

    // Stadium material dimensions are relative to the existing stroke width.
    // The old outer silhouette, layout and readout geometry stay unchanged.
    static constexpr float stadiumLedgeRatio = 1.75f;
    static constexpr float stadiumTrackPosition = 0.48f; // Across the ledge, from the outside.
    static constexpr float stadiumChannelRatio = 0.48f;
    static constexpr float stadiumStripRatio = 0.32f;
    static constexpr float stadiumEnvironmentScale = 0.50f;
    static constexpr float stadiumTopLight = 0.60f * stadiumEnvironmentScale;
    static constexpr float stadiumBottomLight = 0.35f * stadiumEnvironmentScale;
    static constexpr float stadiumSideLight = 0.07f * stadiumEnvironmentScale;
    static constexpr float stadiumHorizontalFalloff = 0.35f;
    static constexpr float stadiumCornerLightPower = 1.2f;
    static constexpr float stadiumBevelRatio = 0.20f;
    static constexpr float stadiumGlassShoulderRatio = 0.60f; // Fraction of glass radius.
    static constexpr float stadiumShadowWidth = radialShadowWidth; // Beyond the face, in stroke widths.
    static constexpr int maxStadiumMaterialDimension = 512;
    static constexpr float stadiumMaterialSupersampling = 2.0f;

    struct StadiumMaterialGeometry
    {
        juce::Rectangle<float> outer, glass, track;
        float ledge, channel, strip;
    };

    static StadiumMaterialGeometry getStadiumMaterialGeometry(const Geometry& geometry)
    {
        const auto outer = geometry.bounds.expanded(geometry.thickness * 0.5f);
        const auto ledge = geometry.thickness * stadiumLedgeRatio;
        // A constant-distance inset reduces both dimensions by twice the
        // inset. The straight length (width - height) must stay unchanged:
        // all nested stadiums share the same two semicircle centres.
        return { outer, outer.reduced(ledge), outer.reduced(ledge * stadiumTrackPosition),
                 ledge, ledge * stadiumChannelRatio, ledge * stadiumStripRatio };
    }

    static float getStadiumHalfStraight(juce::Rectangle<float> bounds)
    {
        return juce::jmax(0.0f, (bounds.getWidth() - bounds.getHeight()) * 0.5f);
    }

    static juce::Path makeStadiumPath(juce::Rectangle<float> bounds)
    {
        juce::Path path;
        if (bounds.isEmpty()) return path;
        const auto radius = bounds.getHeight() * 0.5f;
        const auto halfStraight = getStadiumHalfStraight(bounds);
        const auto left = bounds.getCentreX() - halfStraight;
        const auto right = bounds.getCentreX() + halfStraight;
        const auto y = bounds.getCentreY();
        // Circular quarter-arc Beziers, rather than JUCE's generic rounded
        // rectangle corners. The maximum radial error is about 0.0273% of r.
        constexpr float kappa = 0.5522847498307936f;
        const auto k = radius * kappa;
        path.startNewSubPath(left, y - radius);
        path.lineTo(right, y - radius);
        path.cubicTo(right + k, y - radius, right + radius, y - k, right + radius, y);
        path.cubicTo(right + radius, y + k, right + k, y + radius, right, y + radius);
        path.lineTo(left, y + radius);
        path.cubicTo(left - k, y + radius, left - radius, y + k, left - radius, y);
        path.cubicTo(left - radius, y - k, left - k, y - radius, left, y - radius);
        path.closeSubPath();
        return path;
    }

    static juce::Path makeStadiumRing(juce::Rectangle<float> centreline, float width)
    {
        // Fill the exact two offset contours instead of stroking a flattened
        // path, which can introduce uneven thickness and joins at the caps.
        if (centreline.isEmpty() || width <= 0.0f) return {};
        auto ring = makeStadiumPath(centreline.expanded(width * 0.5f));
        ring.addPath(makeStadiumPath(centreline.reduced(width * 0.5f)));
        ring.setUsingNonZeroWinding(false);
        return ring;
    }

    static float stadiumSmoothstep(float t)
    {
        t = juce::jlimit(0.0f, 1.0f, t);
        return t * t * (3.0f - 2.0f * t);
    }

    static void drawStadiumShadow(juce::Graphics& g, juce::Rectangle<float> shapeBounds,
                                  float thickness)
    {
        const auto face = shapeBounds.expanded(thickness * 0.5f);
        const auto shadowWidth = thickness * stadiumShadowWidth;
        if (face.isEmpty() || shadowWidth <= 0.0f) return;

        // Render the entire soft shadow, including the area outside this
        // component. ControlGroup supplies the offset, max blend and opacity.
        const auto bounds = face.expanded(shadowWidth);
        const auto scale = juce::jmin(
            juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor()),
            static_cast<float>(maxStadiumMaterialDimension) / juce::jmax(bounds.getWidth(), bounds.getHeight()));
        const auto width = juce::jmax(1, static_cast<int>(std::ceil(bounds.getWidth() * scale)));
        const auto height = juce::jmax(1, static_cast<int>(std::ceil(bounds.getHeight() * scale)));
        juce::Image mask(juce::Image::SingleChannel, width, height, true, juce::SoftwareImageType());
        const auto radius = face.getHeight() * 0.5f;
        const auto halfStraight = getStadiumHalfStraight(face);
        const auto pixelWidth = bounds.getWidth() / width;
        const auto pixelHeight = bounds.getHeight() / height;
        {
            juce::Image::BitmapData bitmap(mask, juce::Image::BitmapData::writeOnly);
            for (int row = 0; row < height; ++row)
            {
                const auto y = (static_cast<float>(row) + 0.5f) * pixelHeight;
                const auto dy = bounds.getY() + y - face.getCentreY();
                // Match the radial shadow's vertical bias and smoothstep falloff.
                const auto strength = juce::jmap(y / bounds.getHeight(), 0.4f, 1.0f);
                auto* dst = bitmap.getLinePointer(row);
                for (int column = 0; column < width; ++column)
                {
                    const auto x = bounds.getX() + (static_cast<float>(column) + 0.5f) * pixelWidth;
                    const auto dx = juce::jmax(0.0f, std::abs(x - face.getCentreX()) - halfStraight);
                    const auto distance = std::sqrt(dx * dx + dy * dy) - radius;
                    const auto falloff = 1.0f - stadiumSmoothstep(distance / shadowWidth);
                    dst[column] = static_cast<juce::uint8>(juce::jlimit(0, 255,
                        juce::roundToInt(255.0f * strength * falloff)));
                }
            }
        }
        g.setColour(juce::Colours::black);
        g.drawImage(mask, bounds, juce::RectanglePlacement::stretchToFit, true);
    }

    static juce::Colour getRadialFaceDarkColour()
    {
        return colours::plot.interpolatedWith(juce::Colours::black, 0.08f);
    }

    // Same signed-distance / normal model as HistoryView's rounded frame,
    // specialised to a stadium (the straight part has no vertical sides).
    struct StadiumSurfaceSample
    {
        float depth, direction;
        bool upper;
    };

    static StadiumSurfaceSample sampleStadium(juce::Rectangle<float> bounds, float x, float y)
    {
        const auto radius = bounds.getHeight() * 0.5f;
        const auto localX = x - bounds.getCentreX();
        const auto localY = y - bounds.getCentreY();
        const auto dx = juce::jmax(0.0f, std::abs(localX) - getStadiumHalfStraight(bounds));
        const auto distance = std::sqrt(dx * dx + localY * localY);
        const auto normalY = distance > 0.0f ? std::abs(localY) / distance : 0.0f;
        const auto horizontal = juce::jlimit(0.0f, 1.0f, std::abs(localX) / (bounds.getWidth() * 0.5f));
        return { radius - distance, std::pow(normalY, stadiumCornerLightPower)
                    * (1.0f - stadiumHorizontalFalloff * horizontal * horizontal), localY < 0.0f };
    }

    static void drawStadiumGlass(juce::Graphics& g, juce::Rectangle<float> glass)
    {
        const auto radius = glass.getHeight() * 0.5f;
        const auto base = colours::plot;
        const auto lighting = stadiumEnvironmentScale;
        // A dark, gently convex body. Keep the centre quiet for the readout.
        juce::ColourGradient body(base.interpolatedWith(juce::Colours::white, 0.09f * lighting), glass.getTopLeft(),
            base.interpolatedWith(juce::Colours::white, 0.045f * lighting), glass.getBottomLeft(), false);
        body.addColour(0.24, base.interpolatedWith(juce::Colours::white, 0.025f * lighting));
        body.addColour(0.55, base.darker(0.08f));
        body.addColour(0.80, base.darker(0.025f));
        const auto silhouette = makeStadiumPath(glass);
        g.setGradientFill(body);
        g.fillPath(silhouette);

        juce::Graphics::ScopedSaveState clipState(g);
        if (!g.reduceClipRegion(silhouette)) return;

        // Broad elliptical radial reflections imitate a curved glass surface,
        // not a narrow bevel. Stretch the gradient, not the capsule geometry.
        const auto reflection = [&](float y, float width, float height, float strength)
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(juce::AffineTransform::scale(width, height)
                .translated(glass.getCentreX(), y));
            const auto white = juce::Colours::white;
            juce::ColourGradient gradient(white.withAlpha(strength), { 0.0f, 0.0f },
                white.withAlpha(0.0f), { 1.0f, 0.0f }, true);
            gradient.addColour(0.35, white.withAlpha(strength * 0.78f));
            gradient.addColour(0.70, white.withAlpha(strength * 0.24f));
            g.setGradientFill(gradient);
            g.fillEllipse(-1.0f, -1.0f, 2.0f, 2.0f);
        };
        reflection(glass.getY() + radius * 0.12f, glass.getWidth() * 0.56f, radius * 0.75f, 0.20f * lighting);
        reflection(glass.getBottom() - radius * 0.08f, glass.getWidth() * 0.52f, radius * 0.52f, 0.09f * lighting);
    }

    void rebuildStadiumMaterial(int width, int height, const StadiumMaterialGeometry& material)
    {
        stadiumMaterial = juce::Image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        juce::Image lighting(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        const auto pixelWidth = static_cast<float>(getWidth()) / width;
        const auto pixelHeight = static_cast<float>(getHeight()) / height;
        const auto bevelWidth = material.ledge * stadiumBevelRatio;
        const auto shoulderWidth = material.glass.getHeight() * 0.5f * stadiumGlassShoulderRatio;

        const auto sampleLight = [&](float x, float y) -> juce::Point<float>
        {
            const auto surface = sampleStadium(material.outer, x, y);
            if (surface.depth < 0.0f) return {};
            const auto light = juce::jmap(surface.direction, stadiumSideLight,
                                         surface.upper ? stadiumTopLight : stadiumBottomLight);
            float reflected = 0.0f, shaded = 0.0f;
            if (surface.depth < material.ledge)
            {
                // Flat ledge: confine reflections to the narrow outside bevel
                // and the inside lip, rather than curving the whole annulus.
                const auto outerBevel = 1.0f - stadiumSmoothstep(surface.depth / bevelWidth);
                const auto innerDistance = material.ledge - surface.depth;
                const auto innerBevel = 1.0f - stadiumSmoothstep(innerDistance / bevelWidth);
                const auto innerLight = juce::jmap(surface.direction, stadiumSideLight,
                    surface.upper ? stadiumBottomLight : stadiumTopLight);
                reflected = light * outerBevel + 0.26f * innerLight * innerBevel;
                // The raised glass casts a short contact shadow onto the ledge.
                const auto contact = 1.0f - stadiumSmoothstep(innerDistance / (material.ledge * 0.42f));
                shaded = contact * juce::jmap(surface.direction, 0.19f, surface.upper ? 0.13f : 0.40f);
            }
            else
            {
                // Glass: a broad curved shoulder with a Fresnel-like edge.
                // Unlike the flat ledge, its reflection falls off over a radius.
                const auto depth = surface.depth - material.ledge;
                if (depth >= shoulderWidth) return {};
                const auto u = 1.0f - juce::jlimit(0.0f, 1.0f, depth / shoulderWidth);
                const auto fresnel = std::pow(1.0f - std::sqrt(juce::jmax(0.0f, 1.0f - u * u)), 0.80f);
                reflected = light * (0.82f * fresnel + 0.18f * stadiumSmoothstep(u));
                shaded = 0.16f * (1.0f - surface.direction) * stadiumSmoothstep(u);
            }
            reflected = juce::jlimit(0.0f, 1.0f, reflected);
            // Premultiplied white plus black, as in HistoryView's frame mask.
            return { reflected, reflected + shaded * (1.0f - reflected) };
        };

        {
            juce::Image::BitmapData bevel(lighting, juce::Image::BitmapData::writeOnly);
            for (int row = 0; row < height; ++row)
            {
                const auto y = (static_cast<float>(row) + 0.5f) * pixelHeight;
                auto* bevelRow = bevel.getLinePointer(row);
                for (int column = 0; column < width; ++column)
                {
                    const auto x = (static_cast<float>(column) + 0.5f) * pixelWidth;
                    // Supersample the narrow bevels and glass boundary. Dither
                    // once, after averaging, to keep the cached gradients stable.
                    const auto sx = pixelWidth * 0.25f;
                    const auto sy = pixelHeight * 0.25f;
                    const auto a = sampleLight(x - sx, y - sy);
                    const auto b = sampleLight(x + sx, y - sy);
                    const auto c = sampleLight(x - sx, y + sy);
                    const auto d = sampleLight(x + sx, y + sy);
                    const auto light = (a + b + c + d) * 0.25f;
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
                    juce::PixelARGB bevelPixel;
                    const auto white = quantise(light.x);
                    bevelPixel.setARGB(quantise(light.y), white, white, white);
                    std::memcpy(bevelRow + column * bevel.pixelStride, &bevelPixel, sizeof(bevelPixel));
                }
            }
        }

        juce::Graphics g(stadiumMaterial);
        g.addTransform(juce::AffineTransform::scale(1.0f / pixelWidth, 1.0f / pixelHeight));
        const auto ledgeBase = colours::track.interpolatedWith(colours::panel, 0.42f);
        const juce::ColourGradient ledge(ledgeBase.interpolatedWith(juce::Colours::white, 0.045f * stadiumEnvironmentScale),
            material.outer.getTopLeft(), ledgeBase.darker(0.12f), material.outer.getBottomLeft(), false);
        g.setGradientFill(ledge);
        g.fillPath(makeStadiumPath(material.outer));
        drawStadiumGlass(g, material.glass);
        g.setOpacity(1.0f);
        g.drawImage(lighting, getLocalBounds().toFloat());

        // Recessed dark channel: the actual light strip is narrower than this
        // groove, leaving the flat ledge visible on either side at every value.
        const auto channel = makeStadiumRing(material.track, material.channel);
        const auto strip = makeStadiumRing(material.track, material.strip);
        const auto unfilledStrip = getRadialFaceDarkColour();
        g.setColour(unfilledStrip);
        g.fillPath(channel);
        g.setColour(unfilledStrip.interpolatedWith(juce::Colours::white, 0.06f * stadiumEnvironmentScale));
        g.fillPath(strip);

        // Rasterise the lit strip using exactly the same contours, transform
        // and resolution as the unlit strip. Only its vertical clip changes
        // with the parameter; no separately tessellated live stroke to drift.
        stadiumActiveStrip = juce::Image(juce::Image::ARGB, width, height, true,
                                        juce::SoftwareImageType());
        juce::Graphics active(stadiumActiveStrip);
        active.addTransform(juce::AffineTransform::scale(1.0f / pixelWidth, 1.0f / pixelHeight));
        active.setColour(style.accent.withAlpha(0.20f));
        active.fillPath(channel);
        const auto channelBounds = material.track.expanded(material.channel * 0.5f);
        const juce::ColourGradient stripGradient(style.accent.interpolatedWith(juce::Colours::white, 0.28f),
            channelBounds.getTopLeft(), style.accent, channelBounds.getBottomLeft(), false);
        active.setGradientFill(stripGradient);
        active.fillPath(strip);
    }

    void drawVertical(juce::Graphics& g, const Geometry& geometry, float amount)
    {
        const auto material = getStadiumMaterialGeometry(geometry);
        if (material.glass.isEmpty() || material.ledge <= 0.0f) return;
        if (useFlatRendering(*this))
        {
            const auto ring = makeStadiumRing(geometry.bounds, geometry.thickness);
            g.setColour(colours::display(colours::plot));
            g.fillPath(makeStadiumPath(material.glass));
            g.setColour(colours::display(colours::track));
            g.fillPath(ring);
            if (amount > 0.0f)
            {
                juce::Graphics::ScopedSaveState save(g);
                juce::Path clip;
                clip.addRectangle(material.outer.withTrimmedTop(material.outer.getHeight()*(1.0f-amount)));
                g.reduceClipRegion(clip);
                g.setColour(colours::display(style.accent));
                g.fillPath(ring);
            }
            if (hasKeyboardFocus(false))
            {
                g.setColour(colours::text);
                g.fillPath(makeStadiumRing(material.glass.reduced(1.0f), 1.0f));
            }
            return;
        }
        // A common supersampled grid reduces differences between the analytic
        // lighting mask and vector contours at fractional editor scales.
        const auto scale = juce::jmin(
            juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor())
                * stadiumMaterialSupersampling,
            static_cast<float>(maxStadiumMaterialDimension) / juce::jmax(getWidth(), getHeight()));
        const auto width = juce::jmax(1, static_cast<int>(std::ceil(getWidth() * scale)));
        const auto height = juce::jmax(1, static_cast<int>(std::ceil(getHeight() * scale)));
        if (!stadiumMaterial.isValid() || !stadiumActiveStrip.isValid()
            || stadiumMaterial.getWidth() != width || stadiumMaterial.getHeight() != height)
            rebuildStadiumMaterial(width, height, material);

        g.setOpacity(1.0f);
        g.drawImage(stadiumMaterial, getLocalBounds().toFloat());

        if (amount > 0.0f)
        {
            juce::Graphics::ScopedSaveState save(g);
            // Retain the old vertical fill (both sides rise together). Map
            // the full range to the new channel, with no dead area at either end.
            const auto channelBounds = material.track.expanded(material.channel * 0.5f);
            if (amount < 1.0f)
            {
                juce::Path clip;
                clip.addRectangle(channelBounds.withTrimmedTop(channelBounds.getHeight() * (1.0f - amount)));
                g.reduceClipRegion(clip);
            }

            g.setOpacity(1.0f);
            g.drawImage(stadiumActiveStrip, getLocalBounds().toFloat());
        }
        if (hasKeyboardFocus(false))
        {
            g.setColour(colours::text.withAlpha(0.8f));
            g.fillPath(makeStadiumRing(material.glass.reduced(1.0f), 1.0f));
        }
    }

    double dragProportion(double value)
    {
        if (!dragRange) return valueToProportionOfLength(value);
        return dragRange->convertTo0to1(juce::jlimit(dragRange->start, dragRange->end, value));
    }

    double getUserMaximum() const
    {
        return juce::jlimit(getMinimum(), getMaximum(), userMaximum.value_or(getMaximum()));
    }

    Readout getReadout() const
    {
        const auto value = getDisplayedValue();
        return readoutFormatter ? readoutFormatter(value) : Readout { value, unitSuffix, style.accent };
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
            readout.units = unitSuffix;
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
            || readout.units.trim() == unitSuffix.trim()
            || geometry.valueBounds.isEmpty() || geometry.fontHeight <= 0.0f)
            return std::nullopt;

        const auto bounds = geometry.valueBounds;
        const auto makePath = [&](const juce::String& text, float fontHeight)
        {
            juce::GlyphArrangement glyphs;
            glyphs.addFittedText(fonts.make(fontHeight, Fonts::Style::numeric), text,
                                 bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                                 juce::Justification::centred, 1, 0.6f);
            juce::Path path;
            glyphs.createPath(path);
            return path;
        };

        const Readout raw { getDisplayedValue(), unitSuffix, colours::text };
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
        glyphs.addLineOfText(fonts.make(geometry.fontHeight, Fonts::Style::numeric), getDisplayText(), 0.0f, 0.0f);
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
            initialEditText = juce::String(getDisplayedValue(), 3) + unitSuffix;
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
        setUserValue(juce::jlimit(getMinimum(), getUserMaximum(), value));
    }

    void setUserValue(double value)
    {
        const auto previous = getValue();
        setValue(value, juce::sendNotificationSync);
        const auto delta = getValue() - previous;
        if (onUserValueChange && delta != 0.0) onUserValueChange(delta);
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

    int labelHeight() const { return style.shape == Shape::radial ? 44 : (UiPreferences::simpleGui() ? 27 : 24); }
    static constexpr double dragDistance = 240.0;
    const Fonts& fonts;
    const char* titleKey;
    juce::String unitSuffix;
    juce::String title;
    Style style;
    juce::TextEditor editor;
    std::unique_ptr<GroupBase::HeaderButton> headerButton;
    std::unique_ptr<ValueDial> upper, lower;
    ValueDial* splitOwner = nullptr;
    bool split = false, upperHalf = false;
    juce::Image glowCache;
    std::array<float, 4> glowKey {};
    juce::Image stadiumMaterial, stadiumActiveStrip;
    juce::String initialEditText;
    ReadoutFormatter readoutFormatter;
    ReadoutParser readoutParser;
    std::optional<juce::NormalisableRange<double>> dragRange;
    std::optional<double> userMaximum, displayOverride;
    std::optional<juce::MouseInputSource> activeSource;
    std::optional<ScopedDragNotification> drag;
    juce::Point<float> lastPosition;
    double dragAmount = 0.0;
    bool pressedValue = false;
    bool dragChangedValue = false;
};
}
