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

    TitleGroup(const Fonts& fontsToUse, juce::String titleToUse,
               juce::String subtitleToUse, Style styleToUse,
               Fonts::Style titleStyleToUse = Fonts::Style::headerBold,
               Fonts::Style subtitleStyleToUse = Fonts::Style::headerVersion)
        : GroupBase(fontsToUse, std::move(titleToUse)), subtitle(std::move(subtitleToUse)),
          titleStyle(titleStyleToUse), subtitleStyle(subtitleStyleToUse)
    {
        for (const auto& button : styleToUse.leftButtons)
            addLeftButton(button);
        for (const auto& button : styleToUse.rightButtons)
            addRightButton(button, button.width > 0 ? button.width : button.icon.isEmpty()
                ? juce::jmax(textButtonWidth, textWidth(fonts.make(16.0f), button.name) + 16)
                : buttonWidth);
    }

    int getPreferredHeight() const override { return headerHeight + 2 * titleBarPadding; }
    HeaderButton* getLeftButton(std::size_t index) const { return getHeaderLeftButton(index); }
    HeaderButton* getRightButton(std::size_t index) const { return getHeaderRightButton(index); }
    void setSubtitle(juce::String value)
    {
        if (subtitle == value) return;
        subtitle = std::move(value);
        repaint();
    }
    void setRightButtonVisible(std::size_t index, bool visible)
    {
        auto* button = getRightButton(index);
        if (button == nullptr || button->isVisible() == visible) return;
        button->setVisible(visible);
        resized();
    }

private:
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
        const int titleWidth = textWidth(titleFont, title);
        const int separation = !title.isEmpty() && !subtitle.isEmpty() ? 6 : 0;
        const auto titleArea = textArea.removeFromLeft(juce::jmin(textArea.getWidth(), titleWidth));
        if (!title.isEmpty() && !titleArea.isEmpty())
        {
            if (!UiPreferences::simpleGui() && title.equalsIgnoreCase("LOUDNESS Control"))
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
        if (!subtitle.isEmpty() && !textArea.isEmpty())
            g.drawFittedText(subtitle, textArea, juce::Justification::centredLeft, 1);
    }

    void paintWordmark(juce::Graphics& g, const juce::Font& font, juce::Rectangle<int> area) const
    {
        // Fit both words together, retaining the original spacing and baseline.
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(font, title, static_cast<float>(area.getX()), static_cast<float>(area.getY()),
                             static_cast<float>(area.getWidth()), static_cast<float>(area.getHeight()),
                             juce::Justification::centredLeft, 1);

        juce::Path loudness, control;
        bool secondWord = false;
        for (int i = 0; i < glyphs.getNumGlyphs(); ++i)
        {
            const auto& glyph = glyphs.getGlyph(i);
            // The second word begins at C (or c); this also works if the
            // fitted glyph arrangement omits the intervening space.
            if (glyph.getCharacter() == 'C' || glyph.getCharacter() == 'c')
                secondWord = true;
            glyph.createPath(secondWord ? control : loudness);
        }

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

    static constexpr int titleBarPadding = 8;
    juce::String subtitle;
    Fonts::Style titleStyle, subtitleStyle;
};
}
