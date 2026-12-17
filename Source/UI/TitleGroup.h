#pragma once

#include "GroupBase.h"

namespace loudness::ui
{
class TitleGroup : public GroupBase
{
public:
    struct Style
    {
        std::vector<ButtonStyle> leftButtons;
        std::vector<ButtonStyle> rightButtons; // Left to right, ending at the right edge.
    };

    TitleGroup(const Fonts& fontsToUse, const char* titleToUse,
               juce::String subtitleToUse, Style styleToUse,
               Fonts::Style titleStyleToUse = Fonts::Style::headerBold,
               Fonts::Style subtitleStyleToUse = Fonts::Style::headerVersion)
        : GroupBase(fontsToUse, titleToUse), subtitle(std::move(subtitleToUse)),
          titleStyle(titleStyleToUse), subtitleStyle(subtitleStyleToUse)
    {
        for (const auto& button : styleToUse.leftButtons)
            addLeftButton(button);
        for (const auto& button : styleToUse.rightButtons)
            addRightButton(button, button.width > 0 ? button.width : button.icon.isEmpty()
                ? juce::jmax(textButtonWidth, textWidth(fonts.make(16.0f), button.name.get()) + 16)
                : buttonWidth);
    }

    int getPreferredHeight() const override { return headerHeight + 2 * titleBarPadding; }
    int getMinimumWidth() const
    {
        const auto titleWidth = textWidth(fonts.make(25.0f, titleStyle), title);
        const auto displayedSubtitle = subtitleLabel();
        const auto versionWidth = textWidth(fonts.make(16.0f, subtitleStyle), displayedSubtitle);
        const auto titleMinimum = static_cast<int>(std::ceil(0.85f * titleWidth));
        int width = 2 * headerHorizontalPadding + getHeaderControlsWidth() + titleMinimum + versionWidth;
        if (!title.isEmpty() && !displayedSubtitle.isEmpty()) width += subtitleGap;
       #if JUCE_WINDOWS || JUCE_MAC
        width += buttonWidth + updateGap;
       #endif
        return width;
    }

    HeaderButton* getLeftButton(std::size_t index) const { return getHeaderLeftButton(index); }
    HeaderButton* getRightButton(std::size_t index) const { return getHeaderRightButton(index); }
    void setSubtitle(juce::String value)
    {
        if (subtitle == value) return;
        subtitle = std::move(value);
       #if JUCE_WINDOWS || JUCE_MAC
        if (updateButton != nullptr && updateButton->isVisible()) resized();
       #endif
        repaint();
    }
    void setRightButtonVisible(std::size_t index, bool visible)
    {
        auto* button = getRightButton(index);
        if (button == nullptr || button->isVisible() == visible) return;
        button->setVisible(visible);
        resized();
    }

   #if JUCE_WINDOWS || JUCE_MAC
    HeaderButton& addUpdateButton()
    {
        // Icon adapted from Google's Material Symbols (Apache-2.0).
        const auto upgrade = juce::Drawable::parseSVGPath(
            "M7 20v-1.5h10v1.5H7Zm4.25-4.25v-8.9L8.225 9.875l-1.05-1.05 4.825-4.825 4.825 4.825-1.05 1.05-3.025-3.025v8.9h-1.5Z");
        updateButton = std::make_unique<HeaderButton>(ButtonStyle { text::updateAvailable, upgrade, ButtonMode::latching,
            true, juce::Colour(0xffffbd48) }, fonts);
        updateButton->setClickingTogglesState(false);
        updateButton->setDescription(tr(text::update));
        addChildComponent(*updateButton);
        return *updateButton;
    }

    HeaderButton* getUpdateButton() const { return updateButton.get(); }

    void showUpdateButton(bool visible)
    {
        if (updateButton == nullptr || updateButton->isVisible() == visible) return;
        updateButton->setVisible(visible);
        resized();
    }

    void resized() override
    {
        GroupBase::resized();
        if (updateButton == nullptr || !updateButton->isVisible()) return;
        const auto area = getHeaderTextArea();
        const int side = juce::jmin(buttonWidth, area.getWidth(), area.getHeight());
        const int textEnd = area.getX() + textWidth(fonts.make(25.0f, titleStyle), title)
            + textWidth(fonts.make(16.0f, subtitleStyle), subtitleLabel()) + subtitleGap + updateGap;
        updateButton->setBounds(juce::jmin(textEnd, area.getRight() - side), area.getCentreY() - side / 2, side, side);
    }
   #endif

private:
    juce::String subtitleLabel() const
    {
        return titleKey == text::productTitle && subtitle.isNotEmpty()
            ? tr(text::versionFormat).replace("{version}", subtitle) : subtitle;
    }

    bool hasPanelDecoration() const override { return true; }
    juce::Colour getPanelColour() const override { return colours::panel.brighter(0.05f); }

    juce::Rectangle<int> getHeaderBounds() const override
    {
        auto header = getHeaderArea();
        return header.withSizeKeepingCentre(header.getWidth(), juce::jmin(headerHeight, header.getHeight()));
    }

    void paintHeader(juce::Graphics& g, juce::Rectangle<int> textArea) override
    {
        const auto titleFont = fonts.make(25.0f, titleStyle);
        const auto subtitleFont = fonts.make(16.0f, subtitleStyle);
        const auto displayedSubtitle = subtitleLabel();
        const int separation = !title.isEmpty() && !displayedSubtitle.isEmpty() ? subtitleGap : 0;
       #if JUCE_WINDOWS || JUCE_MAC
        if (updateButton != nullptr && updateButton->isVisible())
            textArea.setRight(juce::jmax(textArea.getX(), updateButton->getX() - updateGap));
       #endif
        const int versionWidth = textWidth(subtitleFont, displayedSubtitle);
        const int titleWidth = juce::jlimit(0, textWidth(titleFont, title), textArea.getWidth() - separation - versionWidth);
        const auto titleArea = textArea.removeFromLeft(juce::jmin(textArea.getWidth(), titleWidth));
        if (!title.isEmpty() && !titleArea.isEmpty())
        {
            if (!UiPreferences::simpleGui() && titleKey == text::productTitle && title.indexOfChar(' ') > 0)
                paintWordmark(g, titleFont, titleArea);
            else
            {
                g.setColour(colours::text);
                g.setFont(titleFont);
                g.drawFittedText(title, titleArea, juce::Justification::centredLeft, 1);
            }
        }
        textArea.removeFromLeft(juce::jmin(separation, textArea.getWidth()));
        g.setColour(colours::text.withAlpha(0.55f));
        g.setFont(subtitleFont);
        if (!displayedSubtitle.isEmpty() && !textArea.isEmpty())
            g.drawFittedText(displayedSubtitle, textArea, juce::Justification::centredLeft, 1);
    }

    void paintWordmark(juce::Graphics& g, const juce::Font& font, juce::Rectangle<int> area) const
    {
        // Fit both words together, retaining the original spacing and baseline.
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(font, title, static_cast<float>(area.getX()), static_cast<float>(area.getY()),
                             static_cast<float>(area.getWidth()), static_cast<float>(area.getHeight()),
                             juce::Justification::centredLeft, 1);

        juce::Path loudness, control;
        const int split = title.indexOfChar(' ');
        for (int i = 0; i < glyphs.getNumGlyphs(); ++i)
            glyphs.getGlyph(i).createPath(i < split ? loudness : control);

        juce::Graphics::ScopedSaveState state(g);
        if (!g.reduceClipRegion(area)) return;
        const auto fillWord = [&](const juce::Path& path, bool upward)
        {
            const auto bounds = path.getBounds();
            if (bounds.isEmpty()) return;
            const auto white = juce::Colours::white;
            juce::ColourGradient gradient(upward ? white : colours::downward,
                                          bounds.getCentreX(), bounds.getY(),
                                          upward ? colours::upward : white,
                                          bounds.getCentreX(), bounds.getBottom(), false);
            gradient.addColour(0.5, white);
            g.setGradientFill(gradient);
            g.fillPath(path);
        };
        fillWord(loudness, false);
        fillWord(control, true);
    }

    static constexpr int titleBarPadding = 8, subtitleGap = 6;
    juce::String subtitle;
    Fonts::Style titleStyle, subtitleStyle;
   #if JUCE_WINDOWS || JUCE_MAC
    static constexpr int updateGap = 6;
    std::unique_ptr<HeaderButton> updateButton;
   #endif
};
}
