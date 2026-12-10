#pragma once

#include "UiCommon.h"
#include "ControlHelpText.h"

namespace loudness::ui
{
// In-editor popover also works in embedded AUv3 views, without a desktop popup.
class ControlHelp final : public juce::Component, private juce::Timer, private juce::FocusChangeListener
{
public:
    ControlHelp(juce::Component& panel, const Fonts& f) : owner(panel), fonts(f)
    {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setAlwaysOnTop(true);
        owner.addMouseListener(this, true);
    }
    ~ControlHelp() override
    {
        if (armed) juce::Desktop::getInstance().removeFocusChangeListener(this);
        stopTimer();
        owner.removeMouseListener(this);
    }

    static void describe(juce::Component& control, const char* message)
    {
        const auto translated = tr(message);
        control.getProperties().set(property(), juce::String::fromUTF8(message));
        control.setDescription(translated);
    }

    static void refreshDescriptions(juce::Component& control)
    {
        if (control.getProperties().contains(property()))
            control.setDescription(tr(control.getProperties()[property()].toString().toRawUTF8()));
        for (auto* child : control.getChildren()) refreshDescriptions(*child);
    }

    void enableHelp(bool on, juce::Component& button)
    {
        if (armed == on) return;
        armed = on;
        auto& desktop = juce::Desktop::getInstance();
        if (on)
        {
            desktop.addFocusChangeListener(this);
            auto* current = controlFor(desktop.getMainMouseSource().getComponentUnderMouse());
            if (current == nullptr) current = controlFor(juce::Component::getCurrentlyFocusedComponent());
            choose(current != nullptr ? current : &button, true);
        }
        else
        {
            lastWasTouch = false;
            desktop.removeFocusChangeListener(this);
            choose(nullptr, true);
        }
    }

    void updateLayout(double scale)
    {
        uiScale = static_cast<float>(std::clamp(scale, 0.70, 1.75));
        if (isVisible()) showTip();
    }

    void paint(juce::Graphics& g) override
    {
        auto box = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(colours::panel);
        g.fillRoundedRectangle(box, 7.0f*uiScale);
        g.setColour(colours::neutral.withAlpha(0.72f));
        g.drawRoundedRectangle(box, 7.0f*uiScale, 1.0f);
        text.draw(g, box.reduced(10.0f*uiScale, 7.0f*uiScale));
    }

private:
    static const juce::Identifier& property()
    {
        static const juce::Identifier id("loudnessControlHelp");
        return id;
    }
    juce::Component* controlFor(juce::Component* c) const
    {
        if (c == nullptr || !owner.isParentOf(c)) return nullptr;
        for (; c != nullptr && c != &owner; c = c->getParentComponent())
            if (c->getProperties().contains(property()) && c->isShowing()) return c;
        return nullptr;
    }
    juce::Component* hit(const juce::MouseEvent& e) const
    {
        return controlFor(owner.getComponentAt(e.getEventRelativeTo(&owner).getPosition()));
    }
    void choose(juce::Component* c, bool immediate)
    {
        if (anchor.getComponent() == c)
        {
            if (immediate && c != nullptr && !isVisible()) showTip();
            return;
        }
        stopTimer();
        setVisible(false);
        anchor = c;
        if (c == nullptr) return;
        if (immediate) showTip(); else startTimer(90);
    }
    void mouseEnter(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseMove(const juce::MouseEvent& e) override
    {
        if (armed && e.source.canHover())
        {
            lastWasTouch = false;
            choose(hit(e), false);
        }
    }
    void mouseExit(const juce::MouseEvent& e) override
    {
        if (armed && e.source.canHover() && !e.mods.isAnyMouseButtonDown()) choose(hit(e), false);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (armed)
        {
            lastWasTouch = !e.source.canHover();
            choose(hit(e), true);
        }
    }
    void globalFocusChanged(juce::Component* c) override
    {
        // Touch can release keyboard focus after a tap. Keep that selection
        // until another control is touched, hovered or given keyboard focus.
        if (armed && (c != nullptr || !lastWasTouch)) choose(controlFor(c), true);
    }
    void timerCallback() override { showTip(); }

    void showTip()
    {
        stopTimer();
        auto* control = anchor.getComponent();
        const auto available = owner.getLocalBounds().reduced(4);
        if (!armed || control == nullptr || !control->isShowing() || available.isEmpty())
        {
            setVisible(false);
            return;
        }
        const int width = std::min(available.getWidth(), juce::roundToInt(285.0f*uiScale));
        juce::AttributedString message;
        const auto language = resolvedUiLanguage(UiPreferences::language());
        if (language == UiLanguage::japanese || language == UiLanguage::simplifiedChinese)
            message.setWordWrap(juce::AttributedString::byChar);
        message.append(control->getDescription(), fonts.make(16.0f*uiScale), colours::text);
        text.createLayout(message, std::max(1.0f, width-21.0f*uiScale));
        const int height = std::min(available.getHeight(), static_cast<int>(std::ceil(text.getHeight()+16.0f*uiScale)));
        const auto target = owner.getLocalArea(control, control->getLocalBounds());
        const int gap = juce::roundToInt(5.0f*uiScale);
        const int y = target.getY()-height-gap >= available.getY() ? target.getY()-height-gap : target.getBottom()+gap;
        setBounds(juce::Rectangle<int>(target.getCentreX()-width/2, y, width, height).constrainedWithin(available));
        setVisible(true);
        toFront(false);
        repaint();
    }

    juce::Component& owner;
    const Fonts& fonts;
    juce::Component::SafePointer<juce::Component> anchor;
    juce::TextLayout text;
    float uiScale = 1.0f;
    bool armed = false, lastWasTouch = false;
};
}
