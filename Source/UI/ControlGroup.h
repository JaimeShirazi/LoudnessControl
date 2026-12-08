#pragma once

#include "GroupBase.h"
#include "ValueDial.h"
#include <optional>

namespace loudness::ui
{
class ControlGroup : public GroupBase
{
public:
    enum class Layout { vertical, horizontal };
    enum class Decoration { panel, none };

    struct Style
    {
        Layout layout = Layout::vertical;
        Decoration decoration = Decoration::panel;
        std::optional<ButtonStyle> leftButton;
        std::optional<ButtonStyle> rightButton;
    };

    ControlGroup(const Fonts& fontsToUse, juce::String titleToUse, Style styleToUse,
                 Fonts::Style titleStyleToUse = Fonts::Style::regular)
        : GroupBase(fontsToUse, std::move(titleToUse)),
          style(std::move(styleToUse)), titleStyle(titleStyleToUse)
    {
        if (style.leftButton) addLeftButton(*style.leftButton);
        if (style.rightButton) addRightButton(*style.rightButton);
    }

    ~ControlGroup() override
    {
        for (const auto& item : items)
            unwatchChild(*item.control);
    }

    // Non-owning: the caller owns controls and must keep them alive while in the group.
    // In horizontal layout all controls receive equal widths; preferredHeight is per item.
    void addControl(juce::Component& control, int preferredHeight)
    {
        jassert(control.getParentComponent() == nullptr);
        items.push_back({ &control, juce::jmax(0, preferredHeight) });
        watchChild(control);
        addAndMakeVisible(control);
        resized();
        repaint();
    }

    int getPreferredHeight() const override
    {
        int height = getTopPadding() + getBottomPadding() + headerHeight;
        if (items.empty()) return height;
        height += getHeaderGap();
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

    HeaderButton* getLeftButton() const { return getHeaderLeftButton(); }
    HeaderButton* getRightButton() const { return getHeaderRightButton(0); }
    static constexpr juce::Point<float> shadowOffset() noexcept { return { shadowOffsetX, shadowOffsetY }; }

    void resized() override
    {
        GroupBase::resized();
        invalidateShadowMask();
        auto body = getLocalBounds();
        const bool simple = UiPreferences::simpleGui();
        const auto sidePadding = simple ? 3 : (style.layout == Layout::horizontal ? compactSidePadding : horizontalPadding);
        const auto headerGap = simple ? 2 : getHeaderGap();
        const auto bottom = simple ? 5 : getBottomPadding();
        const auto extra = getHeaderGap() - headerGap + getBottomPadding() - bottom;
        body.removeFromLeft(sidePadding);
        body.removeFromRight(sidePadding);
        body.removeFromTop(getTopPadding() + headerHeight + headerGap);
        body.removeFromBottom(bottom);
        if (items.empty()) return;
        if (style.layout == Layout::vertical)
        {
            const auto count = static_cast<int>(items.size());
            const auto controlGap = simple ? 3 : gap;
            const auto recovered = extra + (gap - controlGap)*(count - 1);
            for (int i = 0; i < count; ++i)
            {
                const auto& item = items[static_cast<std::size_t>(i)];
                const auto share = recovered*(i + 1)/count - recovered*i/count;
                item.control->setBounds(body.removeFromTop(item.height + share));
                body.removeFromTop(controlGap);
            }
        }
        else
        {
            const auto count = static_cast<int>(items.size());
            const auto usableWidth = juce::jmax(0, body.getWidth() - (count - 1) * compactControlGap);
            int x = body.getX();
            for (int i = 0; i < count; ++i)
            {
                const auto width = (i + 1) * usableWidth / count - i * usableWidth / count;
                items[static_cast<size_t>(i)].control->setBounds(x, body.getY(), width,
                    juce::jmin(body.getHeight(), items[static_cast<size_t>(i)].height + extra));
                x += width + compactControlGap;
            }
        }
    }

    void releaseDecorations() override
    {
        GroupBase::releaseDecorations();
        shadowMask = {};
    }

private:
    bool hasPanelDecoration() const override { return style.decoration == Decoration::panel; }

    juce::Rectangle<int> centredTitleArea(juce::Rectangle<int> textArea) const
    {
        const auto centre = getHeaderBounds().getCentreX();
        const auto halfWidth = juce::jmin(centre - textArea.getX(), textArea.getRight() - centre);
        if (halfWidth <= 0) return {};
        textArea.setX(centre - halfWidth);
        textArea.setWidth(2 * halfWidth);
        return textArea;
    }

    void paintHeader(juce::Graphics& g, juce::Rectangle<int> textArea) override
    {
        if (title.isEmpty()) return;
        g.setColour(colours::text);
        g.setFont(fonts.make(24.0f, titleStyle));
        g.drawFittedText(title, centredTitleArea(textArea), juce::Justification::centred, 1);
    }

    void paintPanelContents(juce::Graphics& g, juce::Rectangle<float> bounds) override
    {
        paintControlShadows(g, bounds);
    }

    void childGeometryChanged() override { invalidateShadowMask(); }

    void paintControlShadows(juce::Graphics& g, juce::Rectangle<float> panelBounds)
    {
        if (panelBounds.isEmpty()) return;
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

        {
            juce::Graphics maskGraphics(shadowMask);
            maskGraphics.addTransform(juce::AffineTransform::translation(shadowOffsetX, shadowOffsetY).followedBy(scale));
            drawTitleShadow(maskGraphics, fonts.make(24.0f, titleStyle), title,
                            centredTitleArea(getHeaderTextArea()).toFloat());
        }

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

    int getTopPadding() const
    {
        // Keep the compact horizontal panels aligned even without header buttons.
        return style.layout == Layout::horizontal || style.leftButton || style.rightButton
            ? headerHorizontalPadding : topPadding;
    }

    int getHeaderGap() const { return style.layout == Layout::horizontal ? compactHeaderGap : gap; }
    int getBottomPadding() const { return bottomPadding; }

    juce::Rectangle<int> getHeaderBounds() const override
    {
        auto header = getHeaderArea();
        header.removeFromTop(getTopPadding());
        return header.removeFromTop(headerHeight);
    }

    struct Item { juce::Component* control; int height; };
    static constexpr int horizontalPadding = 5;
    static constexpr int compactSidePadding = 10;
    static constexpr int compactControlGap = 2;
    static constexpr int compactHeaderGap = 4;
    static constexpr int topPadding = 4;
    static constexpr int bottomPadding = 14;
    static constexpr float shadowTopStrength = 0.5f;
    static constexpr float shadowBottomStrength = 1.0f;
    static constexpr float shadowOffsetX = 0.0f;
    static constexpr float shadowOffsetY = 3.0f;
    static constexpr float shadowOpacity = 0.3f;
    juce::Image shadowMask;
    Style style;
    Fonts::Style titleStyle;
    std::vector<Item> items;
};
}
