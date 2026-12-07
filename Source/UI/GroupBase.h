#pragma once

#include "UiCommon.h"
#include <cstdint>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>
#include <utility>

namespace loudness::ui
{
// Common panel material and header button rendering. Derived groups own their
// respective content, layout policy and public header API.
class GroupBase : public juce::Component, private juce::ComponentListener
{
public:
    class HeaderButton;
    enum class ButtonMode { instant, latching };

    struct ButtonStyle
    {
        juce::String name; // Accessibility / tooltip name.
        juce::Path icon;
        ButtonMode mode = ButtonMode::instant;
        bool initiallyOn = false;
        juce::Colour accent = colours::target;
    };

    ~GroupBase() override
    {
        for (const auto& button : leftButtons) unwatchChild(*button);
        for (const auto& button : rightButtons)
            unwatchChild(*button.control);
    }

    virtual int getPreferredHeight() const = 0;

    void paint(juce::Graphics& g) override final
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        if (hasPanelDecoration() && !bounds.isEmpty())
        {
            g.setColour(getPanelColour());
            g.fillRoundedRectangle(bounds, panelCornerRadius);
            paintPanelContents(g, bounds);
            paintHeaderButtonLighting(g, bounds);
            paintPanelLighting(g, bounds);
        }

        auto textArea = getHeaderBounds();
        textArea.removeFromLeft(static_cast<int>(leftButtons.size()) * (buttonWidth + gap));
        for (const auto& button : rightButtons)
            textArea.removeFromRight(button.width + gap);
        if (!textArea.isEmpty()) paintHeader(g, textArea);
    }

    void resized() override
    {
        panelLightingMask = juce::Image();
        auto header = getHeaderBounds();
        for (auto& button : leftButtons)
        {
            button->setBounds(header.removeFromLeft(buttonWidth));
            header.removeFromLeft(gap);
        }
        // The right-button list is ordered visually, from left to right.
        for (auto it = rightButtons.rbegin(); it != rightButtons.rend(); ++it)
        {
            it->control->setBounds(header.removeFromRight(it->width));
            header.removeFromRight(gap);
        }
        repaint();
    }

protected:
    GroupBase(const Fonts& fontsToUse, juce::String titleToUse)
        : fonts(fontsToUse), title(std::move(titleToUse))
    {
        setName(title);
    }

    virtual bool hasPanelDecoration() const = 0;
    virtual juce::Colour getPanelColour() const { return colours::panel; }
    virtual juce::Rectangle<int> getHeaderBounds() const = 0;
    virtual void paintHeader(juce::Graphics&, juce::Rectangle<int>) = 0;
    virtual void paintPanelContents(juce::Graphics&, juce::Rectangle<float>) {}
    virtual void childGeometryChanged() { repaint(); }

    void watchChild(juce::Component& child) { child.addComponentListener(this); }
    void unwatchChild(juce::Component& child) { child.removeComponentListener(this); }

    void addLeftButton(const ButtonStyle& buttonStyle)
    {
        leftButtons.push_back(createButton(buttonStyle));
    }

    void addRightButton(const ButtonStyle& buttonStyle, int width = buttonWidth)
    {
        rightButtons.push_back({ createButton(buttonStyle), width });
    }

    juce::Button* getHeaderLeftButton(std::size_t index = 0) const
    {
        return index < leftButtons.size() ? leftButtons[index].get() : nullptr;
    }
    HeaderButton* getHeaderRightButton(std::size_t index) const
    {
        return index < rightButtons.size() ? rightButtons[index].control.get() : nullptr;
    }

    juce::Rectangle<int> getHeaderArea() const
    {
        auto header = getLocalBounds();
        header.removeFromLeft(headerHorizontalPadding);
        header.removeFromRight(headerHorizontalPadding);
        return header;
    }

    static int textWidth(const juce::Font& font, const juce::String& text)
    {
        if (text.isEmpty()) return 0;
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, text, 0.0f, 0.0f);
        return static_cast<int>(std::ceil(glyphs.getBoundingBox(0, -1, true).getWidth())) + 3;
    }

    static constexpr int headerHorizontalPadding = 8;
    static constexpr int gap = 8, headerHeight = 40, buttonWidth = 40, textButtonWidth = 88;
    static constexpr float panelCornerRadius = 24.0f;
    static constexpr int maxShadowMaskDimension = 2048;
    const Fonts& fonts;
    const juce::String title;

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

private:
    void componentMovedOrResized(juce::Component&, bool, bool) override { childGeometryChanged(); }
    void componentVisibilityChanged(juce::Component&) override { childGeometryChanged(); }
    void componentParentHierarchyChanged(juce::Component&) override { childGeometryChanged(); }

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

public:
    class HeaderButton final : public juce::Button
    {
    public:
        HeaderButton(const ButtonStyle& s, const Fonts& f) : juce::Button(s.name), style(s), fonts(f)
        {
            setTitle(s.name);
            setWantsKeyboardFocus(true);
            setTriggeredOnMouseDown(false); // A mouse click or touch tap activates on release.
            setClickingTogglesState(s.mode == ButtonMode::latching);
            if (s.mode == ButtonMode::latching)
                setToggleState(s.initiallyOn, juce::dontSendNotification);
        }

        void setAccent(juce::Colour colour)
        {
            if (style.accent == colour) return;
            style.accent = colour;
            if (auto* parent = getParentComponent()) parent->repaint(getBounds().expanded(9));
            repaint();
        }
        void setActiveIcon(juce::Path path) { activeIcon = std::move(path); repaint(); }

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
            const auto& icon = active && !activeIcon.isEmpty() ? activeIcon : style.icon;
            if (!icon.isEmpty())
                g.fillPath(icon, icon.getTransformToScaleToFit(area.reduced(8.0f), true));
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
        juce::Path activeIcon;
        const Fonts& fonts;
        std::optional<juce::MouseInputSource> pressSource;
        bool lastExteriorActive = false;
    };

private:
    void paintHeaderButtonLighting(juce::Graphics& g, juce::Rectangle<float> panelBounds)
    {
        juce::Graphics::ScopedSaveState panelState(g);
        juce::Path panel;
        panel.addRoundedRectangle(panelBounds, panelCornerRadius);
        if (!g.reduceClipRegion(panel)) return;

        const auto paintButton = [&](HeaderButton* button)
        {
            if (button == nullptr || !button->isVisible()) return;
            juce::Graphics::ScopedSaveState buttonState(g);
            g.setOrigin(button->getX(), button->getY());
            button->paintExteriorLighting(g);
        };
        for (const auto& button : leftButtons) paintButton(button.get());
        for (const auto& button : rightButtons)
            paintButton(button.control.get());
    }

    std::unique_ptr<HeaderButton> createButton(const ButtonStyle& buttonStyle)
    {
        auto button = std::make_unique<HeaderButton>(buttonStyle, fonts);
        watchChild(*button);
        addAndMakeVisible(*button);
        return button;
    }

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
    struct RightButton { std::unique_ptr<HeaderButton> control; int width; };
    juce::Image panelLightingMask;
    std::vector<std::unique_ptr<HeaderButton>> leftButtons;
    std::vector<RightButton> rightButtons;
};
}
