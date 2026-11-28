#pragma once

#include "ControlGroup.h"
#include "HistoryView.h"
#include "LayoutScale.h"
#include "SettingsOverlay.h"
#include "ValueDial.h"
#include <array>

namespace loudness::ui
{
class LoudnessEditorView : public juce::Component
{
public:
    enum class DialId { target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed };

    // Sizes are logical UI units. Change these to adjust the layout, not the scale formula.
    struct Layout
    {
        int sideWidth = 224;
        int centreMinWidth = 280;
        int padding = 8;
        int gap = 8;
        int largeDialHeight = 218;
        int smallDialHeight = 104;
    };

    explicit LoudnessEditorView(Fonts fontsToUse = {}, juce::String version = "v1.0")
        : LoudnessEditorView(std::move(fontsToUse), std::move(version), Layout{}) {}

    LoudnessEditorView(Fonts fontsToUse, juce::String version, Layout layoutToUse)
        : fonts(std::move(fontsToUse)), layout(layoutToUse),
          target(fonts, "Target", { ValueDial::Shape::radial, colours::target, " LUFS", 0 }),
          speed(fonts, "Speed", { ValueDial::Shape::radial, colours::neutral, "%", 0 }),
          downward(fonts, "Downward", { ValueDial::Shape::radial, colours::downward, "%", 0 }),
          upward(fonts, "Upward", { ValueDial::Shape::radial, colours::upward, "%", 0 }),
          silence(fonts, "Silence", { ValueDial::Shape::vertical, colours::silence, " LUFS", 0 }),
          pregain(fonts, "Pregain", { ValueDial::Shape::vertical, colours::pregain, " dB", 1 }),
          limiterTarget(fonts, "Target", { ValueDial::Shape::vertical, colours::neutral, " dB", 1 }),
          limiterSpeed(fonts, "Speed", { ValueDial::Shape::vertical, colours::neutral, "%", 0 }),
          titleBar(fonts, "LOUDNESS Control", std::move(version), titleStyle(), loudness::ui::Fonts::Style::headerBold, loudness::ui::Fonts::Style::headerVersion),
          algorithm(fonts, "Algorithm", {}, verticalStyle()),
          compress(fonts, "Compress", {}, verticalStyle()),
          utilities(fonts, {}, {}, utilityStyle()),
          limit(fonts, "Limit", {}, limiterStyle()),
          history(fonts), settings(fonts)
    {
        setOpaque(true);
        addAndMakeVisible(root);
        for (auto* component : std::array<juce::Component*, 6> {
                 &titleBar, &algorithm, &compress, &utilities, &limit, &history })
            root.addAndMakeVisible(*component);
        addChildComponent(settings); // Above the root, initially hidden.

        algorithm.addControl(target, layout.largeDialHeight);
        algorithm.addControl(speed, layout.largeDialHeight);
        compress.addControl(downward, layout.largeDialHeight);
        compress.addControl(upward, layout.largeDialHeight);
        utilities.addControl(silence, layout.smallDialHeight);
        utilities.addControl(pregain, layout.smallDialHeight);
        limit.addControl(limiterTarget, layout.smallDialHeight);
        limit.addControl(limiterSpeed, layout.smallDialHeight);

        // Temporary ranges and values, subject to change.
        initialise(target, -30.0, -6.0, 1.0, -14.0);
        initialise(speed, 0.0, 100.0, 1.0, 50.0);
        initialise(downward, 0.0, 100.0, 1.0, 50.0);
        initialise(upward, 0.0, 100.0, 1.0, 50.0);
        initialise(silence, -70.0, -10.0, 1.0, -40.0);
        initialise(pregain, -12.0, 12.0, 0.1, 2.0);
        initialise(limiterTarget, -12.0, 0.0, 0.1, -1.0);
        initialise(limiterSpeed, 0.0, 100.0, 1.0, 50.0);

        getSettingsButton().onClick = [this] { showSettings(true); };
        getSilenceButton().onClick = [this] { refreshToggleAppearance(); };
        getLimiterButton().onClick = [this] { refreshToggleAppearance(); };
        getLimiterLinkButton().onClick = [this] { refreshToggleAppearance(); };
        settings.onScaleChanged = [this](double value) { setBaseScale(value); };
        settings.onDismiss = [this] { showSettings(false); };
        refreshToggleAppearance();
    }

    ValueDial& getDial(DialId id)
    {
        switch (id)
        {
            case DialId::target:        return target;
            case DialId::speed:         return speed;
            case DialId::downward:      return downward;
            case DialId::upward:        return upward;
            case DialId::silence:       return silence;
            case DialId::pregain:       return pregain;
            case DialId::limiterTarget: return limiterTarget;
            case DialId::limiterSpeed:  return limiterSpeed;
        }
        jassertfalse;
        return target;
    }

    juce::Button& getSilenceButton()    { return *utilities.getLeftButton(); }
    juce::Button& getLimiterButton()    { return *limit.getLeftButton(); }
    juce::Button& getLimiterLinkButton(){ return *limit.getRightButton(); }
    juce::Button& getSettingsButton()   { return *titleBar.getRightButton(); }
    
    // Temporary toggle visualisation, subject to replacement when logic is implemented.
    void refreshToggleAppearance()
    {
        silence.setAlpha(getSilenceButton().getToggleState() ? 1.0f : 0.45f);
        const bool limiterOn = getLimiterButton().getToggleState();
        limiterTarget.setAlpha(limiterOn ? 1.0f : 0.45f);
        limiterSpeed.setAlpha(limiterOn && !getLimiterLinkButton().getToggleState() ? 1.0f : 0.45f);
    }

    double getBaseScale() const { return baseScale; }
    double getEffectiveScale() const { return effectiveScale; }
    void setBaseScale(double scale)
    {
        baseScale = std::round(100.0 * juce::jlimit(SettingsOverlay::minimumScale,
                                                    SettingsOverlay::maximumScale, scale)) / 100.0;
        settings.setBaseScale(baseScale);
        resized();
    }

    juce::Point<int> getMinimumLogicalSize() const
    {
        const int leftHeight = algorithm.getPreferredHeight() + layout.gap + utilities.getPreferredHeight();
        const int rightHeight = compress.getPreferredHeight() + layout.gap + limit.getPreferredHeight();
        return { 2 * layout.padding + 2 * layout.sideWidth + 2 * layout.gap + layout.centreMinWidth,
                 2 * layout.padding + titleBar.getPreferredHeight() + layout.gap
                                  + juce::jmax(leftHeight, rightHeight) };
    }

    void paint(juce::Graphics& g) override { g.fillAll(colours::background); }

    void resized() override
    {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        const auto minimum = getMinimumLogicalSize();
        const auto fit = LayoutScale::calculate(getWidth(), getHeight(), minimum.x, minimum.y, baseScale);
        effectiveScale = fit.effective;
        root.setTransform(juce::AffineTransform::scale(static_cast<float>(effectiveScale)));
        root.setBounds(0, 0, fit.logicalWidth, fit.logicalHeight);

        auto remaining = root.getLocalBounds().reduced(layout.padding);
        titleBar.setBounds(remaining.removeFromTop(titleBar.getPreferredHeight()));
        remaining.removeFromTop(layout.gap);
        auto left = remaining.removeFromLeft(layout.sideWidth);
        remaining.removeFromLeft(layout.gap);
        auto right = remaining.removeFromRight(layout.sideWidth);
        remaining.removeFromRight(layout.gap);
        history.setBounds(remaining);

        // Both columns stay top-anchored. Only the history gets excess height.
        algorithm.setBounds(left.removeFromTop(algorithm.getPreferredHeight()));
        left.removeFromTop(layout.gap);
        utilities.setBounds(left.removeFromTop(utilities.getPreferredHeight()));
        compress.setBounds(right.removeFromTop(compress.getPreferredHeight()));
        right.removeFromTop(layout.gap);
        limit.setBounds(right.removeFromTop(limit.getPreferredHeight()));
        settings.setBounds(getLocalBounds());
    }

private:
    void showSettings(bool visible)
    {
        root.setEnabled(!visible);
        settings.setVisible(visible);
        if (visible)
        {
            settings.toFront(false);
            settings.focusDismiss();
        }
        else
            getSettingsButton().grabKeyboardFocus();
    }

    static void initialise(ValueDial& dial, double low, double high, double step, double value)
    {
        dial.setRange(low, high, step);
        dial.setValue(value);
    }

    static ControlGroup::Style verticalStyle() { return {}; }
    static ControlGroup::Style titleStyle()
    {
        ControlGroup::Style s;
        s.decoration = ControlGroup::Decoration::titleBar;
        s.layout = ControlGroup::Layout::horizontal;
        s.rightButton = ControlGroup::ButtonStyle { "Settings", icons::gear() };
        return s;
    }
    static ControlGroup::Style utilityStyle()
    {
        ControlGroup::Style s;
        s.layout = ControlGroup::Layout::horizontal;
        s.leftButton = ControlGroup::ButtonStyle { "Enable silence threshold", icons::power(),
            ControlGroup::ButtonMode::latching, true, colours::silence };
        return s;
    }
    static ControlGroup::Style limiterStyle()
    {
        ControlGroup::Style s;
        s.layout = ControlGroup::Layout::horizontal;
        s.leftButton = ControlGroup::ButtonStyle { "Enable limiter", icons::power(),
            ControlGroup::ButtonMode::latching, true, colours::neutral };
        s.rightButton = ControlGroup::ButtonStyle { "Link limiter speed", icons::link(),
            ControlGroup::ButtonMode::latching, true, colours::target };
        return s;
    }

    Fonts fonts;
    Layout layout;
    double baseScale = 1.0, effectiveScale = 1.0;
    juce::Component root;
    // Groups are declared after their non-owning children, so groups die first.
    ValueDial target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed;
    ControlGroup titleBar, algorithm, compress, utilities, limit;
    HistoryView history;
    SettingsOverlay settings;
};
}
