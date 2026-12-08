#pragma once

#include "UiCommon.h"
#include "../Parameters.h"

namespace loudness::ui
{
// Edit the panel's help text here. Dial entries follow parameters::DialId.
namespace helpText
{
    inline constexpr std::array<const char*, parameters::dials.size()> dials {{
        "Sets the loudness the compressor works toward, in LUFS.", // Target
        "Sets how quickly the leveller and spectral EQ follow changes in the signal.", // Algorithm Speed
        "Reduces loud passages toward Target. Higher values apply more gain reduction.", // Downward
        "Raises quiet passages toward Target, above the silence threshold.", // Upward
        "Sets where quiet material starts to use the Silence Compress setting.", // Silence Threshold
        "Adjusts input gain before spectral processing and compression.", // Pregain
        "Sets the peak ceiling for the processed signal before Dry Mix.", // Limiter Peak
        "Sets the limiter response. Unlink it to use a speed independent of the main Speed dial.", // Limiter Speed
        "Sets gain in the silence region. Positive values add a fixed boost. Negative values attenuate toward the quiet floor.", // Silence Compress
        "Balances sustained left/right differences and adapts width. Higher values keep the bass more centred while bringing the stereo image toward a neutral spread.", // Spatial Balance
        "Adapts the tonal balance of the signal. Higher values correct more of the difference from the spectral target.", // Spectral Independence
        "Blends in the processed signal. At 100% you hear the fully processed output." // Dry Mix
    }};
    inline constexpr auto delta = "Auditions the difference between the final output and the original input, including spectral and stereo changes.";
    inline constexpr auto help = "Shows help for the control you hover, tap or select. Tap again to turn help off.";
    inline constexpr auto sidechain = "Uses the host sidechain to control gain on the main track. With no sidechain bus, the main input controls gain.";
    inline constexpr auto settings = "Opens the plug-in settings.";
    inline constexpr auto generator = "Adds derived bass and treble where Spectral Independence detects missing bandwidth. Switch it off to hear the adaptive EQ alone.";
    inline constexpr auto silence = "Enables the silence threshold and its separate compression setting.";
    inline constexpr auto silenceLink = "Links Silence Compress to Upward Compression. Unlink to set the quiet-region gain independently.";
    inline constexpr auto limiter = "Enables peak limiting on the processed signal.";
    inline constexpr auto limiterLink = "Links limiter speed to Speed. In split mode, tap to cycle through downward (red), upward (green) and independent.";
    inline constexpr auto splitSpeed = "Split Speed into separate downward and upward compression speeds. Tap again for shared speed. Spectral EQ uses the average of the two speeds while split.";
    inline constexpr auto cutSpeed = "Sets how quickly downward compression follows loud passages.";
    inline constexpr auto liftSpeed = "Sets how quickly upward compression follows quiet passages.";
    inline constexpr auto history = "Shows the processed programme. During Delta audition the grey trace is hidden and the gain highlights are solid. Red and green show compression, orange shows limiting and yellow shows the silence contribution.";
    inline constexpr auto scale = "Changes the size of the plug-in controls.";
    inline constexpr auto doneSettings = "Closes Settings and keeps your changes.";
    inline constexpr auto revertSettings = "Restores the values from when you opened Settings.";
    inline constexpr auto timings = "Copies audio and interface timing measurements to the clipboard.";
}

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
        control.getProperties().set(property(), translated);
        control.setDescription(translated);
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
        message.append(control->getProperties()[property()].toString(), fonts.make(16.0f*uiScale), colours::text);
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
