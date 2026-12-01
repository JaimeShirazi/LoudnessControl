#pragma once

#include "UiCommon.h"
#include "ValueDial.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <utility>

namespace loudness::ui
{
class ControlGroup : public juce::Component, private juce::ComponentListener
{
public:
    enum class Layout { vertical, horizontal };
    enum class Decoration { panel, titleBar, none };
    enum class ButtonMode { instant, latching };

    struct ButtonStyle
    {
        juce::String name; // Accessibility / tooltip name.
        juce::Path icon;
        ButtonMode mode = ButtonMode::instant;
        bool initiallyOn = false;
        juce::Colour accent = colours::target;
    };

    struct Style
    {
        Layout layout = Layout::vertical;
        Decoration decoration = Decoration::panel;
        std::optional<ButtonStyle> leftButton;
        std::optional<ButtonStyle> rightButton;
        std::optional<ButtonStyle> beforeRightButton;
    };

    ControlGroup(const Fonts& fontsToUse, juce::String titleToUse,
                 juce::String subtitleToUse, Style styleToUse,
                loudness::ui::Fonts::Style titleStyleToUse = loudness::ui::Fonts::Style::regular,
                loudness::ui::Fonts::Style subtitleStyleToUse = loudness::ui::Fonts::Style::regular)
        : fonts(fontsToUse), title(std::move(titleToUse)),
          subtitle(std::move(subtitleToUse)), style(std::move(styleToUse)),
          titleStyle(titleStyleToUse), subtitleStyle(subtitleStyleToUse)
    {
        setName(title);
        if (style.leftButton)  leftButton = createButton(*style.leftButton);
        if (style.beforeRightButton) beforeRightButton = createButton(*style.beforeRightButton);
        if (style.rightButton) rightButton = createButton(*style.rightButton);
    }

    ~ControlGroup() override
    {
        for (const auto& item : items)
            item.control->removeComponentListener(this);
        for (auto* button : { leftButton.get(), beforeRightButton.get(), rightButton.get() })
            if (button != nullptr) button->removeComponentListener(this);
    }

    // Non-owning: the caller owns controls and must keep them alive while in the group.
    // In horizontal layout all controls receive equal widths; preferredHeight is per item.
    void addControl(juce::Component& control, int preferredHeight)
    {
        jassert(control.getParentComponent() == nullptr);
        items.push_back({ &control, juce::jmax(0, preferredHeight) });
        control.addComponentListener(this);
        addAndMakeVisible(control);
        resized();
        repaint();
    }

    int getPreferredHeight() const
    {
        int height = getTopPadding() + getBottomPadding() + headerHeight;
        if (items.empty()) return height;
        height += gap;
        if (style.layout == Layout::vertical)
        {
            for (const auto& item : items) height += item.height;
            height += gap * (static_cast<int>(items.size()) - 1);
        }
        else
        {
            int tallest = 0;
            for (const auto& item : items) tallest = juce::jmax(tallest, item.height);
            height += tallest;
        }
        return height;
    }

    juce::Button* getLeftButton() const { return leftButton.get(); }
    juce::Button* getBeforeRightButton() const { return beforeRightButton.get(); }
    juce::Button* getRightButton() const { return rightButton.get(); }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (style.decoration != Decoration::none)
        {
            const auto titleBar = style.decoration == Decoration::titleBar;
            g.setColour(titleBar ? colours::panel.brighter(0.05f) : colours::panel);
            g.fillRoundedRectangle(bounds, panelCornerRadius);
            paintControlShadows(g, bounds);
            paintHeaderButtonLighting(g, bounds);
            paintPanelLighting(g, bounds);
        }

        auto textArea = getHeaderBounds();
        if (leftButton)  textArea.removeFromLeft(buttonWidth + gap);
        if (rightButton) textArea.removeFromRight(buttonWidth + gap);
        if (beforeRightButton) textArea.removeFromRight(textButtonWidth + gap);
        if (textArea.isEmpty()) return;

        const bool titleBar = style.decoration == Decoration::titleBar;
        const auto titleFont = fonts.make(titleBar ? 25.0f : 24.0f, titleStyle);
        const auto subtitleFont = fonts.make(titleBar ? 16.0f : 15.0f, subtitleStyle);
        const int titleWidth = textWidth(titleFont, title);
        const int subtitleWidth = textWidth(subtitleFont, subtitle);
        const int separation = !title.isEmpty() && !subtitle.isEmpty() ? 6 : 0;
        if (titleBar)
        {
            constexpr int titleLeftPadding = 10;
            textArea.removeFromLeft(juce::jmin(titleLeftPadding, textArea.getWidth()));
        }
        else
        {
            const auto blockWidth = juce::jmin(textArea.getWidth(), titleWidth + separation + subtitleWidth);
            textArea = textArea.withSizeKeepingCentre(blockWidth, textArea.getHeight());
        }
        auto titleArea = textArea.removeFromLeft(juce::jmin(textArea.getWidth(), titleWidth));
        g.setColour(colours::text);
        g.setFont(titleFont);
        if (!title.isEmpty() && !titleArea.isEmpty())
            g.drawFittedText(title, titleArea, juce::Justification::centredLeft, 1);
        textArea.removeFromLeft(juce::jmin(separation, textArea.getWidth()));
        g.setColour(colours::text.withAlpha(0.55f));
        g.setFont(subtitleFont);
        if (!subtitle.isEmpty() && !textArea.isEmpty())
            g.drawFittedText(subtitle, textArea, juce::Justification::centredLeft, 1);
    }

    void resized() override
    {
        panelLightingMask = juce::Image();
        invalidateShadowMask();
        auto header = getHeaderBounds();
        if (leftButton)  leftButton->setBounds(header.removeFromLeft(buttonWidth));
        if (rightButton) rightButton->setBounds(header.removeFromRight(buttonWidth));
        if (beforeRightButton)
        {
            header.removeFromRight(gap);
            beforeRightButton->setBounds(header.removeFromRight(textButtonWidth));
        }
        auto body = getLocalBounds();
        body.removeFromLeft(horizontalPadding);
        body.removeFromRight(horizontalPadding);
        body.removeFromTop(getTopPadding() + headerHeight + gap);
        body.removeFromBottom(getBottomPadding());
        if (items.empty()) return;
        if (style.layout == Layout::vertical)
        {
            for (const auto& item : items)
            {
                item.control->setBounds(body.removeFromTop(item.height));
                body.removeFromTop(gap);
            }
        }
        else
        {
            const auto count = static_cast<int>(items.size());
            const auto usableWidth = juce::jmax(0, body.getWidth() - (count - 1) * gap);
            int x = body.getX();
            for (int i = 0; i < count; ++i)
            {
                const auto width = (i + 1) * usableWidth / count - i * usableWidth / count;
                items[static_cast<size_t>(i)].control->setBounds(x, body.getY(), width,
                    juce::jmin(body.getHeight(), items[static_cast<size_t>(i)].height));
                x += width + gap;
            }
        }
    }

private:
    juce::Point<int> getMaskDimensions(juce::Graphics& g) const
    {
        const auto bounds = getLocalBounds();
        if (bounds.isEmpty()) return {};
        const auto scale = juce::jmin(
            juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor()),
            static_cast<float>(maxShadowMaskDimension) / juce::jmax(bounds.getWidth(), bounds.getHeight()));
        return { juce::jmax(1, static_cast<int>(std::ceil(bounds.getWidth() * scale))),
                 juce::jmax(1, static_cast<int>(std::ceil(bounds.getHeight() * scale))) };
    }

    void paintPanelLighting(juce::Graphics& g, juce::Rectangle<float> panelBounds)
    {
        if (panelBounds.isEmpty()) return;
        const auto size = getMaskDimensions(g);
        if (size.x <= 0 || size.y <= 0) return;
        if (!panelLightingMask.isValid() || panelLightingMask.getWidth() != size.x
            || panelLightingMask.getHeight() != size.y)
            rebuildPanelLightingMask(size.x, size.y, panelBounds);

        // The mask contains both the reflected rim and the inward scatter,
        // with antialiased coverage of the rounded panel baked in once.
        g.setColour(juce::Colours::white);
        g.drawImage(panelLightingMask, getLocalBounds().toFloat(),
                    juce::RectanglePlacement::stretchToFit, true);
    }

    void rebuildPanelLightingMask(int width, int height, juce::Rectangle<float> panelBounds)
    {
        panelLightingMask = juce::Image(juce::Image::SingleChannel, width, height, true,
                                       juce::SoftwareImageType());
        const auto halfWidth = panelBounds.getWidth() * 0.5f;
        const auto halfHeight = panelBounds.getHeight() * 0.5f;
        const auto radius = juce::jmin(panelCornerRadius, halfWidth, halfHeight);
        const auto centre = panelBounds.getCentre();
        const auto pixelWidth = static_cast<float>(getWidth()) / width;
        const auto pixelHeight = static_cast<float>(getHeight()) / height;
        const auto pixelReach = juce::jmax(pixelWidth, pixelHeight);

        // Signed distance and outward normal of a rounded rectangle. The
        // straight sides and curved corners share the same lighting equation.
        const auto sample = [&](float x, float y)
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
            if (depth < 0.0f || depth >= panelGlowWidth) return 0.0f;

            const auto normalY = cornerDistance > 0.0f ? oy / cornerDistance
                : (qy >= qx ? 1.0f : 0.0f);
            const auto source = localY < 0.0f ? panelTopLight : panelBottomLight;
            const auto horizontal = juce::jlimit(0.0f, 1.0f, std::abs(localX) / halfWidth);
            const auto centreWeight = 1.0f - panelHorizontalFalloff * horizontal * horizontal;
            const auto directional = std::pow(normalY, panelCornerLightPower) * centreWeight;
            const auto light = juce::jmap(directional, panelSideLight, source);

            const auto rimT = juce::jlimit(0.0f, 1.0f, depth / panelBevelWidth);
            const auto rim = light * (1.0f - rimT * rimT * (3.0f - 2.0f * rimT));

            // Same rounded-normal Fresnel profile as the dial rims, spread
            // over a wider inward distance to simulate murky glass scattering.
            const auto u = 1.0f - depth / panelGlowWidth;
            const auto normalZ = std::sqrt(juce::jmax(0.0f, 1.0f - u * u));
            const auto fresnel = std::pow(1.0f - normalZ, panelGlowPower);
            const auto glowLight = juce::jmap(light / panelTopLight, panelGlowAmbient, 1.0f);
            const auto glow = panelGlowOpacity * glowLight * fresnel;
            return rim + glow * (1.0f - rim);
        };

        juce::Image::BitmapData bitmap(panelLightingMask, juce::Image::BitmapData::writeOnly);
        for (int row = 0; row < height; ++row)
        {
            const auto y = (static_cast<float>(row) + 0.5f) * pixelHeight;
            const auto dy = std::abs(y - centre.y);
            auto* dst = bitmap.getLinePointer(row);
            for (int column = 0; column < width; ++column)
            {
                const auto x = (static_cast<float>(column) + 0.5f) * pixelWidth;
                const auto dx = std::abs(x - centre.x);
                // Skip the unlit interior, including a conservative corner margin.
                if (dx < halfWidth - radius - panelGlowWidth - pixelReach
                    && dy < halfHeight - radius - panelGlowWidth - pixelReach)
                    continue;

                // Supersample the thin bevel and rounded outer silhouette.
                // The broad glow is smooth enough to sample at the pixel centre.
                float alpha;
                if (dx >= halfWidth - radius - panelBevelWidth - pixelReach
                    || dy >= halfHeight - radius - panelBevelWidth - pixelReach)
                {
                    const auto sx = pixelWidth * 0.25f;
                    const auto sy = pixelHeight * 0.25f;
                    alpha = 0.25f * (sample(x - sx, y - sy) + sample(x + sx, y - sy)
                                   + sample(x - sx, y + sy) + sample(x + sx, y + sy));
                }
                else
                    alpha = sample(x, y);

                // Stable spatial dither avoids visible 8-bit contours in the
                // low-opacity glow. It never adds light outside the silhouette.
                auto hash = static_cast<std::uint32_t>(column) * 0x8da6b343u
                          ^ static_cast<std::uint32_t>(row) * 0xd8163841u;
                hash ^= hash >> 16;
                hash *= 0x7feb352du;
                hash ^= hash >> 15;
                const auto rounding = static_cast<float>(hash & 0xffffu) / 65536.0f;
                dst[column] = static_cast<juce::uint8>(juce::jlimit(0, 255,
                    static_cast<int>(alpha * 255.0f + rounding)));
            }
        }
    }

    void paintControlShadows(juce::Graphics& g, juce::Rectangle<float> panelBounds)
    {
        if (items.empty() || panelBounds.isEmpty()) return;
        juce::Graphics::ScopedSaveState panelState(g);
        juce::Path panel;
        panel.addRoundedRectangle(panelBounds, panelCornerRadius);
        if (!g.reduceClipRegion(panel)) return;

        const auto bounds = getLocalBounds();
        if (bounds.isEmpty()) return;
        const auto size = getMaskDimensions(g);
        const auto width = size.x;
        const auto height = size.y;

        // Static shadows are independent of parameter changes. Only rebuild on
        // geometry/visibility changes or a change in the physical pixel scale.
        if (!shadowMask.isValid() || shadowMask.getWidth() != width || shadowMask.getHeight() != height)
            rebuildShadowMask(width, height);

        // The rounded panel clip is applied only at composition, not to each
        // source. All shadows share one final opacity after the maximum blend.
        g.setColour(juce::Colours::black.withAlpha(shadowOpacity));
        g.drawImage(shadowMask, bounds.toFloat(), juce::RectanglePlacement::stretchToFit, true);
    }

    void rebuildShadowMask(int width, int height)
    {
        shadowMask = juce::Image(juce::Image::SingleChannel, width, height, true,
                                 juce::SoftwareImageType());
        juce::Image scratch(juce::Image::SingleChannel, width, height, true,
                            juce::SoftwareImageType());
        const auto scale = juce::AffineTransform::scale(
            static_cast<float>(width) / getWidth(), static_cast<float>(height) / getHeight());

        // Each shadow must be rasterised independently, including the title and
        // dial belonging to the same ValueDial. Source-over would accumulate
        // partially transparent shadows even with a capped final layer opacity.
        for (const auto& item : items)
        {
            auto* dial = dynamic_cast<ValueDial*>(item.control);
            if (dial == nullptr || dial->getParentComponent() != this || !dial->hasShadow())
                continue;

            const auto origin = getLocalPoint(dial, juce::Point<float>(0.0f, 0.0f));
            const auto x = getLocalPoint(dial, juce::Point<float>(1.0f, 0.0f));
            const auto y = getLocalPoint(dial, juce::Point<float>(0.0f, 1.0f));
            const auto transform = juce::AffineTransform::fromTargetPoints(
                origin.x, origin.y, x.x, x.y, y.x, y.y)
                .translated(shadowOffsetX, shadowOffsetY).followedBy(scale);

            for (const auto part : { ValueDial::ShadowPart::dial, ValueDial::ShadowPart::title })
            {
                scratch.clear(scratch.getBounds());
                {
                    juce::Graphics maskGraphics(scratch);
                    maskGraphics.addTransform(transform);
                    dial->paintShadow(maskGraphics, part);
                }
                // SingleChannel stores one alpha byte per pixel. Max preserves
                // the strongest contribution without increasing overlap opacity.
                const juce::Image::BitmapData source(scratch, juce::Image::BitmapData::readOnly);
                juce::Image::BitmapData destination(shadowMask, juce::Image::BitmapData::readWrite);
                for (int row = 0; row < height; ++row)
                {
                    const auto* src = source.getLinePointer(row);
                    auto* dst = destination.getLinePointer(row);
                    for (int column = 0; column < width; ++column)
                        dst[column] = juce::jmax(dst[column], src[column]);
                }
            }
        }

        // Apply the panel-space fade after the maximum blend, once per cache
        // rebuild. It affects every child shadow equally at a given height.
        juce::Image::BitmapData faded(shadowMask, juce::Image::BitmapData::readWrite);
        for (int row = 0; row < height; ++row)
        {
            const auto t = height > 1 ? static_cast<float>(row) / (height - 1) : 0.5f;
            const auto strength = juce::jmap(t, shadowTopStrength, shadowBottomStrength);
            auto* dst = faded.getLinePointer(row);
            for (int column = 0; column < width; ++column)
                dst[column] = static_cast<juce::uint8>(juce::jlimit(0, 255,
                    static_cast<int>(dst[column] * strength + 0.5f)));
        }
    }

    // The old shadow may extend beyond the child's dirty rectangle. Invalidate
    // the whole panel when its controls change position, size or visibility.
    void invalidateShadowMask()
    {
        shadowMask = juce::Image();
        repaint();
    }

    void componentMovedOrResized(juce::Component&, bool, bool) override { invalidateShadowMask(); }
    void componentVisibilityChanged(juce::Component&) override { invalidateShadowMask(); }
    void componentParentHierarchyChanged(juce::Component&) override { invalidateShadowMask(); }

    class HeaderButton final : public juce::Button
    {
    public:
        HeaderButton(const ButtonStyle& s, const Fonts& f) : juce::Button(s.name), style(s), fonts(f)
        {
            setTitle(s.name);
            setTooltip(s.name);
            setWantsKeyboardFocus(true);
            setTriggeredOnMouseDown(false); // A mouse click or touch tap activates on release.
            setClickingTogglesState(s.mode == ButtonMode::latching);
            if (s.mode == ButtonMode::latching)
                setToggleState(s.initiallyOn, juce::dontSendNotification);
        }

        void mouseEnter(const juce::MouseEvent& e) override
        {
            if (!pressSource || *pressSource == e.source) juce::Button::mouseEnter(e);
        }

        void mouseExit(const juce::MouseEvent& e) override
        {
            if (!pressSource || *pressSource == e.source) juce::Button::mouseExit(e);
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (!isEnabled() || pressSource || (e.source.isMouse() && !e.mods.isLeftButtonDown())) return;
            pressSource = e.source;
            juce::Button::mouseDown(e);
        }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (pressSource && *pressSource == e.source) juce::Button::mouseDrag(e);
        }

        void mouseUp(const juce::MouseEvent& e) override
        {
            if (!pressSource || *pressSource != e.source) return;
            pressSource.reset();
            // Preserve native click/toggle dispatch; cancel a release outside the hit area.
            if (!getLocalBounds().toFloat().contains(e.position)) juce::Button::mouseDrag(e);
            juce::Button::mouseUp(e);
        }

        void enablementChanged() override
        {
            if (!isEnabled()) pressSource.reset();
            juce::Button::enablementChanged();
        }

        void buttonStateChanged() override
        {
            juce::Button::buttonStateChanged();
            const bool active = style.mode == ButtonMode::latching && getToggleState();
            if (active == lastExteriorActive) return;
            lastExteriorActive = active;

            // The group paints the glow beyond our component bounds. Repaint
            // that area on toggle changes, including silent parameter updates.
            if (auto* parent = getParentComponent())
                parent->repaint(getBounds().expanded(static_cast<int>(std::ceil(buttonGlowWidth)) + 2));
        }

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto area = getFaceBounds();
            if (area.isEmpty()) return;
            const auto radius = getFaceRadius(area);
            const bool active = style.mode == ButtonMode::latching && getToggleState();
            const auto fill = active ? style.accent.withAlpha(down ? 0.35f : highlighted ? 0.24f : 0.16f)
                                     : colours::background.withAlpha(down ? 0.95f : highlighted ? 0.65f : 0.35f);
            const auto outline = active ? style.accent.withAlpha(0.45f)
                                        : colours::border.withAlpha(0.50f);

            // A gently lit surface, with the same overhead light as the panel.
            const auto top = fill.interpolatedWith(juce::Colours::white.withAlpha(fill.getFloatAlpha()),
                                                   buttonFaceLight);
            const juce::ColourGradient face(top, area.getCentreX(), area.getY(),
                                            fill.darker(buttonFaceShade), area.getCentreX(), area.getBottom(), false);
            g.setGradientFill(face);
            g.fillRoundedRectangle(area, radius);
            g.setColour(outline);
            g.drawRoundedRectangle(area.reduced(0.5f), juce::jmax(0.0f, radius - 0.5f), 1.0f);

            // The bevel and inward scatter share the button's reflection colour.
            // The outward scatter is painted independently by the group.
            if (ensureLightingMasks(g))
            {
                const auto reflection = active
                    ? juce::Colours::white.interpolatedWith(style.accent, buttonActiveReflectionTint)
                    : juce::Colours::white;
                g.setColour(reflection);
                g.drawImage(bevelMask, lightingBounds, juce::RectanglePlacement::stretchToFit, true);
            }
            if (hasKeyboardFocus(false))
            {
                g.setColour(active ? style.accent.withAlpha(0.90f) : colours::text.withAlpha(0.95f));
                g.drawRoundedRectangle(area.reduced(0.5f), juce::jmax(0.0f, radius - 0.5f), 1.0f);
            }
            g.setColour(active ? style.accent : colours::text.withAlpha(
                style.mode == ButtonMode::latching ? (style.icon.isEmpty() ? 0.80f : 0.55f) : 1.0f));
            if (!style.icon.isEmpty())
                g.fillPath(style.icon, style.icon.getTransformToScaleToFit(area.reduced(8.0f), true));
            else
            {
                g.setFont(fonts.make(16.0f));
                g.drawText(style.name, area.toNearestInt(), juce::Justification::centred, false);
            }
        }
        // Called in button-local coordinates by the group, without the
        // button's component clip. Tint the cached mask at composition time.
        void paintExteriorLighting(juce::Graphics& g)
        {
            if (!isVisible() || !ensureLightingMasks(g)) return;
            const bool active = style.mode == ButtonMode::latching && getToggleState();
            g.setColour(active
                ? juce::Colours::white.interpolatedWith(style.accent, buttonActiveExteriorTint)
                : juce::Colours::white);
            g.drawImage(exteriorMask, lightingBounds, juce::RectanglePlacement::stretchToFit, true);
        }

    private:
        juce::Rectangle<float> getFaceBounds() const { return getLocalBounds().toFloat().reduced(3.0f); }

        static float getFaceRadius(juce::Rectangle<float> area)
        {
            return juce::jmin(buttonCornerRadius, area.getWidth() * 0.5f, area.getHeight() * 0.5f);
        }

        bool ensureLightingMasks(juce::Graphics& g)
        {
            const auto area = getFaceBounds();
            if (area.isEmpty()) return false;
            const auto bounds = area.expanded(buttonGlowWidth);
            const auto scale = juce::jmin(
                juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor()),
                512.0f / juce::jmax(bounds.getWidth(), bounds.getHeight()));
            const auto width = juce::jmax(1, static_cast<int>(std::ceil(bounds.getWidth() * scale)));
            const auto height = juce::jmax(1, static_cast<int>(std::ceil(bounds.getHeight() * scale)));
            if (!exteriorMask.isValid() || !bevelMask.isValid() || lightingBounds != bounds
                || exteriorMask.getWidth() != width || exteriorMask.getHeight() != height)
                rebuildLightingMasks(area, bounds, width, height);
            return exteriorMask.isValid() && bevelMask.isValid();
        }

        void rebuildLightingMasks(juce::Rectangle<float> area, juce::Rectangle<float> bounds,
                                  int width, int height)
        {
            lightingBounds = bounds;
            exteriorMask = juce::Image(juce::Image::SingleChannel, width, height, true,
                                        juce::SoftwareImageType());
            bevelMask = juce::Image(juce::Image::SingleChannel, width, height, true,
                                     juce::SoftwareImageType());
            const auto centre = area.getCentre();
            const auto halfWidth = area.getWidth() * 0.5f;
            const auto halfHeight = area.getHeight() * 0.5f;
            const auto radius = getFaceRadius(area);
            const auto pixelWidth = bounds.getWidth() / width;
            const auto pixelHeight = bounds.getHeight() / height;

            struct Sample { float exterior, bevel; };
            const auto sample = [&](float x, float y) -> Sample
            {
                // Same rounded-rectangle normals and environmental sources
                // as the panel. Positive distance is OUTSIDE the button.
                const auto localX = x - centre.x;
                const auto localY = y - centre.y;
                const auto qx = std::abs(localX) - (halfWidth - radius);
                const auto qy = std::abs(localY) - (halfHeight - radius);
                const auto ox = juce::jmax(0.0f, qx);
                const auto oy = juce::jmax(0.0f, qy);
                const auto cornerDistance = std::sqrt(ox * ox + oy * oy);
                const auto distance = cornerDistance + juce::jmin(0.0f, juce::jmax(qx, qy)) - radius;
                if (distance >= buttonGlowWidth
                    || distance <= -juce::jmax(buttonBevelWidth, buttonInnerGlowWidth)) return {};

                const auto normalY = cornerDistance > 0.0f ? oy / cornerDistance
                    : (qy >= qx ? 1.0f : 0.0f);
                const auto source = localY < 0.0f ? panelTopLight : panelBottomLight;
                const auto horizontal = juce::jlimit(0.0f, 1.0f, std::abs(localX) / halfWidth);
                const auto directional = std::pow(normalY, panelCornerLightPower)
                    * (1.0f - panelHorizontalFalloff * horizontal * horizontal);
                const auto light = juce::jmap(directional, panelSideLight, source);

                const auto glowLight = juce::jmap(juce::jlimit(0.0f, 1.0f, light / juce::jmax(0.001f, panelTopLight)),
                                                  panelGlowAmbient, 1.0f);
                const auto fresnelFalloff = [](float depth, float width, float power)
                {
                    if (width <= 0.0f || depth >= width) return 0.0f;
                    const auto u = 1.0f - juce::jlimit(0.0f, 1.0f, depth / width);
                    const auto normalZ = std::sqrt(juce::jmax(0.0f, 1.0f - u * u));
                    return std::pow(1.0f - normalZ, power);
                };

                if (distance < 0.0f)
                {
                    const auto depth = -distance;
                    const auto t = juce::jlimit(0.0f, 1.0f, depth / buttonBevelWidth);
                    const auto rim = buttonReflectionStrength * light * (1.0f - t * t * (3.0f - 2.0f * t));
                    const auto scatter = buttonInnerGlowOpacity * glowLight
                        * fresnelFalloff(depth, buttonInnerGlowWidth, buttonInnerGlowPower);
                    // Both contributions are tinted together at paint time.
                    return { 0.0f, rim + scatter * (1.0f - rim) };
                }

                // The panel's inward Fresnel profile, mirrored to the exterior.
                return { buttonGlowOpacity * glowLight
                    * fresnelFalloff(distance, buttonGlowWidth, buttonGlowPower), 0.0f };
            };

            juce::Image::BitmapData exterior(exteriorMask, juce::Image::BitmapData::writeOnly);
            juce::Image::BitmapData bevel(bevelMask, juce::Image::BitmapData::writeOnly);
            for (int row = 0; row < height; ++row)
            {
                auto* outer = exterior.getLinePointer(row);
                auto* inner = bevel.getLinePointer(row);
                const auto y = bounds.getY() + (static_cast<float>(row) + 0.5f) * pixelHeight;
                for (int column = 0; column < width; ++column)
                {
                    const auto x = bounds.getX() + (static_cast<float>(column) + 0.5f) * pixelWidth;
                    // Four subpixel samples give the rim smooth, stable coverage.
                    const auto sx = pixelWidth * 0.25f;
                    const auto sy = pixelHeight * 0.25f;
                    const auto a = sample(x - sx, y - sy);
                    const auto b = sample(x + sx, y - sy);
                    const auto c = sample(x - sx, y + sy);
                    const auto d = sample(x + sx, y + sy);
                    const auto quantise = [](float alpha)
                    {
                        return static_cast<juce::uint8>(juce::jlimit(0, 255,
                            static_cast<int>(alpha * 255.0f + 0.5f)));
                    };
                    outer[column] = quantise(0.25f * (a.exterior + b.exterior + c.exterior + d.exterior));
                    inner[column] = quantise(0.25f * (a.bevel + b.bevel + c.bevel + d.bevel));
                }
            }
        }

        static constexpr float buttonCornerRadius = 14.0f;
        static constexpr float buttonActiveReflectionTint = 0.65f;
        static constexpr float buttonActiveExteriorTint = 0.65f;
        static constexpr float buttonInnerGlowWidth = 7.0f;
        static constexpr float buttonInnerGlowOpacity = 0.38f;
        static constexpr float buttonInnerGlowPower = 0.75f;
        static constexpr float buttonBevelWidth = 1.5f;
        static constexpr float buttonReflectionStrength = 0.85f;
        static constexpr float buttonGlowWidth = 7.0f;
        static constexpr float buttonGlowOpacity = 0.22f;
        static constexpr float buttonGlowPower = 1.0f;
        static constexpr float buttonFaceLight = 0.10f;
        static constexpr float buttonFaceShade = 0.12f;
        juce::Image exteriorMask, bevelMask;
        juce::Rectangle<float> lightingBounds;
        ButtonStyle style;
        const Fonts& fonts;
        std::optional<juce::MouseInputSource> pressSource;
        bool lastExteriorActive = false;
    };

    void paintHeaderButtonLighting(juce::Graphics& g, juce::Rectangle<float> panelBounds)
    {
        juce::Graphics::ScopedSaveState panelState(g);
        juce::Path panel;
        panel.addRoundedRectangle(panelBounds, panelCornerRadius);
        if (!g.reduceClipRegion(panel)) return;

        for (auto* button : { leftButton.get(), beforeRightButton.get(), rightButton.get() })
        {
            if (button == nullptr || !button->isVisible()) continue;
            juce::Graphics::ScopedSaveState buttonState(g);
            g.setOrigin(button->getX(), button->getY());
            button->paintExteriorLighting(g);
        }
    }

    std::unique_ptr<HeaderButton> createButton(const ButtonStyle& buttonStyle)
    {
        auto button = std::make_unique<HeaderButton>(buttonStyle, fonts);
        button->addComponentListener(this);
        addAndMakeVisible(*button);
        return button;
    }

    static int textWidth(const juce::Font& font, const juce::String& text)
    {
        if (text.isEmpty()) return 0;
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, text, 0.0f, 0.0f);
        return static_cast<int>(std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth())) + 3;
    }

    int getTopPadding() const
    {
        if (style.decoration == Decoration::titleBar) return titleBarPadding;
        // Match the top and side clearances of the header buttons.
        if (style.leftButton || style.rightButton || style.beforeRightButton)
            return headerHorizontalPadding;
        return topPadding;
    }
    int getBottomPadding() const { return style.decoration == Decoration::titleBar ? titleBarPadding : bottomPadding; }

    juce::Rectangle<int> getHeaderBounds() const
    {
        auto header = getLocalBounds();
        header.removeFromLeft(headerHorizontalPadding);
        header.removeFromRight(headerHorizontalPadding);
        // The standalone title bar must stay vertically centred, independent
        // of the asymmetric body padding used by the dial panels.
        if (style.decoration == Decoration::titleBar && items.empty())
            return header.withSizeKeepingCentre(header.getWidth(), juce::jmin(headerHeight, header.getHeight()));
        header.removeFromTop(getTopPadding());
        return header.removeFromTop(headerHeight);
    }

    struct Item { juce::Component* control; int height; };
    static constexpr int horizontalPadding = 5;
    static constexpr int topPadding = 4;
    static constexpr int bottomPadding = 14;
    static constexpr int titleBarPadding = 8;
    static constexpr int headerHorizontalPadding = 8;
    static constexpr int gap = 8, headerHeight = 40, buttonWidth = 40, textButtonWidth = 88;
    static constexpr float panelCornerRadius = 24.0f;
    static constexpr float panelBevelWidth = 2.25f; // Logical pixels.
    static constexpr float panelTopLight = 0.6f;
    static constexpr float panelBottomLight = 0.35f;
    static constexpr float panelSideLight = 0.07f;
    static constexpr float panelHorizontalFalloff = 0.35f;
    static constexpr float panelCornerLightPower = 1.2f;
    static constexpr float panelGlowWidth = 48.0f; // Logical pixels inward.
    static constexpr float panelGlowOpacity = 0.15f;
    static constexpr float panelGlowPower = 1.4f;
    static constexpr float panelGlowAmbient = 0.28f;
    static constexpr float shadowTopStrength = 0.5f;
    static constexpr float shadowBottomStrength = 1.0f;
    static constexpr float shadowOffsetX = 0.0f;
    static constexpr float shadowOffsetY = 3.0f;
    static constexpr float shadowOpacity = 0.3f;
    static constexpr int maxShadowMaskDimension = 2048;
    juce::Image shadowMask;
    juce::Image panelLightingMask;
    const Fonts& fonts;
    juce::String title, subtitle;
    Style style;
    loudness::ui::Fonts::Style titleStyle, subtitleStyle;
    std::vector<Item> items;
    std::unique_ptr<HeaderButton> leftButton, rightButton, beforeRightButton;
};
}
