#pragma once

#include "GroupBase.h"
#include <functional>

namespace loudness::ui
{
// Inline popover anchored to an existing HeaderButton. The viewport and
// dismissal behaviour are shared by the preset and device menus.
class DropdownMenu : public juce::Component
{
public:
    struct Row
    {
        juce::String text;
        int depth = 0;
        bool selected = false;
        std::function<void()> choose;
        std::function<void(juce::Component&)> context;
        GroupBase::HeaderButton::MenuMark mark = GroupBase::HeaderButton::MenuMark::none;
    };

    explicit DropdownMenu(const Fonts& fontsToUse, bool plainRows = false) : fonts(fontsToUse), plain(plainRows)
    {
        addAndMakeVisible(body);
        body.addAndMakeVisible(viewport);
        viewport.setViewedComponent(&list, false);
        viewport.setScrollBarsShown(true, false);
        setWantsKeyboardFocus(true);
        setAlwaysOnTop(true);
    }

    void open(GroupBase::HeaderButton& button, juce::Component& parent)
    {
        anchor = &button;
        if (getParentComponent() != &parent) parent.addChildComponent(*this);
        setBounds(parent.getLocalBounds());
        setVisible(true);
        resized();
        toFront(true);
        grabKeyboardFocus();
    }

    void close() { setVisible(false); }

    void replaceRows(std::vector<Row> rows)
    {
        const auto position = viewport.getViewPositionY();
        entries.clear();
        for (auto& row : rows)
        {
            auto button = std::make_unique<GroupBase::HeaderButton>(GroupBase::ButtonStyle {
                row.text, {}, GroupBase::ButtonMode::latching, row.selected, colours::target }, fonts);
            button->setClickingTogglesState(false);
            if (plain) button->setPlainMenuRow(row.mark);
            button->setEnabled(static_cast<bool>(row.choose));
            // Choosing a folder can rebuild the list. Run after the button's
            // event dispatch so its current row can be destroyed safely.
            button->onClick = [safe = juce::Component::SafePointer<DropdownMenu>(this),
                               choose = std::move(row.choose)]
            {
                juce::MessageManager::callAsync([safe, choose]
                {
                    if (safe != nullptr && safe->isVisible() && choose) choose();
                });
            };
            if (row.context)
                button->onContext = [item = button.get(), callback = std::move(row.context)] { callback(*item); };
            list.addAndMakeVisible(*button);
            entries.push_back({ std::move(button), row.depth });
        }
        resized();
        viewport.setViewPosition(0, position);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        close();
        if (anchor != nullptr) anchor->grabKeyboardFocus();
        return true;
    }

    void mouseDown(const juce::MouseEvent&) override { close(); }

    void resized() override
    {
        const auto bounds = getLocalBounds().reduced(4);
        if (bounds.isEmpty() || anchor == nullptr) return;
        const auto origin = getLocalArea(anchor.getComponent(), anchor->getLocalBounds());
        const auto width = juce::jmin(380, bounds.getWidth());
        const auto footerHeight = footer != nullptr ? 45 : 0;
        const auto rowsHeight = static_cast<int>(entries.size()) * rowHeight;
        const auto below = juce::jmax(0, bounds.getBottom() - origin.getBottom());
        const auto above = juce::jmax(0, origin.getY() - bounds.getY());
        const auto desired = juce::jmin(310, rowsHeight + footerHeight + 12);
        const bool opensAbove = below < desired && above > below;
        const auto height = juce::jmin(opensAbove ? above : below, desired);
        const auto x = juce::jlimit(bounds.getX(), bounds.getRight() - width, origin.getRight() - width);
        body.setBounds(x, opensAbove ? origin.getY() - height : origin.getBottom(), width, height);
        auto inside = body.getLocalBounds().reduced(6);
        if (footer != nullptr) footer->setBounds(inside.removeFromBottom(footerHeight));
        viewport.setBounds(inside);
        list.setSize(juce::jmax(0, inside.getWidth() - (rowsHeight > inside.getHeight()
                                ? viewport.getScrollBarThickness() : 0)), rowsHeight);
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            const auto indent = juce::jmin(list.getWidth()/3, 14*entries[i].depth);
            entries[i].button->setBounds(indent, static_cast<int>(i)*rowHeight,
                                         list.getWidth()-indent, rowHeight);
        }
    }

protected:
    void setFooter(juce::Component& component)
    {
        footer = &component;
        body.addAndMakeVisible(component);
    }

private:
    struct Body : juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(colours::display(colours::panel));
            g.fillRoundedRectangle(bounds, 9.0f);
            g.setColour(colours::display(colours::border));
            g.drawRoundedRectangle(bounds, 9.0f, 1.0f);
        }
    };
    struct Entry { std::unique_ptr<GroupBase::HeaderButton> button; int depth; };

    const Fonts& fonts;
    Body body;
    juce::Component list;
    juce::Viewport viewport;
    std::vector<Entry> entries;
    juce::Component::SafePointer<GroupBase::HeaderButton> anchor;
    juce::Component* footer = nullptr;
    const bool plain;
    static constexpr int rowHeight = 33;
};
}
