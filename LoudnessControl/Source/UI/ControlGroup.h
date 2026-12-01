#pragma once

#include "UiCommon.h"
#include "ValueDial.h"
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
        int height = padding * 2 + headerHeight;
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
            g.fillRoundedRectangle(bounds, 16.0f);
            paintControlShadows(g, bounds);
            g.setColour(colours::border);
            g.drawRoundedRectangle(bounds, 16.0f, 1.0f);
        }

        auto textArea = getHeaderBounds();
        if (leftButton)  textArea.removeFromLeft(buttonWidth + gap);
        if (rightButton) textArea.removeFromRight(buttonWidth + gap);
        if (beforeRightButton) textArea.removeFromRight(textButtonWidth + gap);
        if (textArea.isEmpty()) return;

        const bool titleBar = style.decoration == Decoration::titleBar;
        const auto titleFont = fonts.make(titleBar ? 25.0f : 20.0f, titleStyle);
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
        invalidateShadowMask();
        auto header = getHeaderBounds();
        if (leftButton)  leftButton->setBounds(header.removeFromLeft(buttonWidth));
        if (rightButton) rightButton->setBounds(header.removeFromRight(buttonWidth));
        if (beforeRightButton)
        {
            header.removeFromRight(gap);
            beforeRightButton->setBounds(header.removeFromRight(textButtonWidth));
        }
        auto body = getLocalBounds().reduced(padding);
        body.removeFromTop(headerHeight + gap);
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
    void paintControlShadows(juce::Graphics& g, juce::Rectangle<float> panelBounds)
    {
        if (items.empty() || panelBounds.isEmpty()) return;
        juce::Graphics::ScopedSaveState panelState(g);
        juce::Path panel;
        panel.addRoundedRectangle(panelBounds, 16.0f);
        if (!g.reduceClipRegion(panel)) return;

        const auto bounds = getLocalBounds();
        if (bounds.isEmpty()) return;
        const auto scale = juce::jmin(
            juce::jmax(0.5f, g.getInternalContext().getPhysicalPixelScaleFactor()),
            static_cast<float>(maxShadowMaskDimension) / juce::jmax(bounds.getWidth(), bounds.getHeight()));
        const auto width = juce::jmax(1, static_cast<int>(std::ceil(bounds.getWidth() * scale)));
        const auto height = juce::jmax(1, static_cast<int>(std::ceil(bounds.getHeight() * scale)));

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

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto area = getLocalBounds().toFloat().reduced(3.0f);
            const bool active = style.mode == ButtonMode::latching && getToggleState();
            g.setColour(active ? style.accent.withAlpha(down ? 0.35f : highlighted ? 0.24f : 0.16f)
                               : colours::background.withAlpha(down ? 0.95f : highlighted ? 0.65f : 0.35f));
            g.fillRoundedRectangle(area, 5.0f);
            if (hasKeyboardFocus(false))
            {
                g.setColour(colours::text);
                g.drawRoundedRectangle(area.reduced(0.5f), 5.0f, 1.0f);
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
    private:
        ButtonStyle style;
        const Fonts& fonts;
        std::optional<juce::MouseInputSource> pressSource;
    };

    std::unique_ptr<HeaderButton> createButton(const ButtonStyle& buttonStyle)
    {
        auto button = std::make_unique<HeaderButton>(buttonStyle, fonts);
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

    juce::Rectangle<int> getHeaderBounds() const
    {
        return getLocalBounds().reduced(padding).removeFromTop(headerHeight);
    }

    struct Item { juce::Component* control; int height; };
    static constexpr int padding = 8, gap = 8, headerHeight = 40, buttonWidth = 40, textButtonWidth = 88;
    static constexpr float shadowOffsetX = 0.0f;
    static constexpr float shadowOffsetY = 3.0f;
    static constexpr float shadowOpacity = 0.3f;
    static constexpr int maxShadowMaskDimension = 2048;
    juce::Image shadowMask;
    const Fonts& fonts;
    juce::String title, subtitle;
    Style style;
    loudness::ui::Fonts::Style titleStyle, subtitleStyle;
    std::vector<Item> items;
    std::unique_ptr<HeaderButton> leftButton, rightButton, beforeRightButton;
};
}
