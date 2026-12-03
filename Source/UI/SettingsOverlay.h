#pragma once

#include "ControlHelp.h"
#include <functional>

namespace loudness::ui
{
class SettingsOverlay : public juce::Component
{
public:
    static constexpr double minimumScale = 0.5, maximumScale = 1.75;
    std::function<void(double)> onScaleChanged;
    std::function<void()> onDismiss;

    explicit SettingsOverlay(const Fonts& fonts)
        : dialog(fonts)
    {
        addAndMakeVisible(dialog);
        ControlHelp::describe(dialog.scale, helpText::scale);
        ControlHelp::describe(dialog.dismiss, helpText::done);
       #if LOUDNESS_PROFILE
        ControlHelp::describe(dialog.copyTimings, helpText::timings);
       #endif
        dialog.scale.onValueChange = [this]
        {
            dialog.repaint();
            if (onScaleChanged) onScaleChanged(dialog.scale.getValue());
        };
        dialog.dismiss.onClick = [this] { if (onDismiss) onDismiss(); };
        setWantsKeyboardFocus(true);
    }

    void setBaseScale(double value)
    {
        dialog.scale.setValue(value, juce::dontSendNotification);
        dialog.repaint();
    }

   #if LOUDNESS_PROFILE
    void setTimingExport(std::function<void()> copy) { dialog.copyTimings.onClick = std::move(copy); }
   #endif

    void focusDismiss() { dialog.dismiss.grabKeyboardFocus(); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (onDismiss) onDismiss();
            return true;
        }
        return false;
    }

    void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black.withAlpha(0.68f)); }

    void resized() override
    {
        constexpr float w = 360.0f, h = 184.0f;
        const auto scale = juce::jmin(1.0f, juce::jmin(getWidth() / (w + 16.0f),
                                                       getHeight() / (h + 16.0f)));
        if (scale <= 0.0f) return;
        dialog.setBounds(0, 0, static_cast<int>(w), static_cast<int>(h));
        dialog.setTransform(juce::AffineTransform::scale(scale).translated(
            (getWidth() - w * scale) * 0.5f, (getHeight() - h * scale) * 0.5f));
    }

private:
    class Dialog final : public juce::Component
    {
        class ButtonLookAndFeel final : public juce::LookAndFeel_V4
        {
        public:
            explicit ButtonLookAndFeel(const Fonts& f) : fonts(f) {}
            juce::Font getTextButtonFont(juce::TextButton&, int) override { return fonts.make(17.0f); }
        private:
            const Fonts& fonts;
        };
    public:
        explicit Dialog(const Fonts& f) : fonts(f), buttonLookAndFeel(f)
        {
            scale.setName("UI scale");
            scale.setTitle("UI scale");
            scale.setSliderStyle(juce::Slider::LinearHorizontal);
            scale.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            scale.setRange(minimumScale, maximumScale, 0.01);
            scale.setValue(1.0, juce::dontSendNotification);
            scale.setNumDecimalPlacesToDisplay(2);
            scale.setColour(juce::Slider::trackColourId, colours::target);
            scale.setColour(juce::Slider::backgroundColourId, colours::track);
            scale.setColour(juce::Slider::thumbColourId, colours::text);
            scale.setWantsKeyboardFocus(true);
            addAndMakeVisible(scale);
            dismiss.setLookAndFeel(&buttonLookAndFeel);
            dismiss.setColour(juce::TextButton::buttonColourId, colours::track);
            dismiss.setColour(juce::TextButton::textColourOffId, colours::text);
            dismiss.setWantsKeyboardFocus(true);
            addAndMakeVisible(dismiss);
           #if LOUDNESS_PROFILE
            addAndMakeVisible(copyTimings);
           #endif
        }
        ~Dialog() override { dismiss.setLookAndFeel(nullptr); }

        void paint(juce::Graphics& g) override
        {
            auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(colours::panel);
            g.fillRoundedRectangle(bounds, 8.0f);
            g.setColour(colours::border);
            g.drawRoundedRectangle(bounds, 8.0f, 1.0f);
            g.setColour(colours::text);
            g.setFont(fonts.make(24.0f));
            g.drawText("Settings", 16, 12, getWidth() - 32, 32, juce::Justification::centredLeft);
            g.setFont(fonts.make(17.0f));
            g.drawText("UI scale", 16, 53, 160, 26, juce::Justification::centredLeft);
            g.drawText(juce::String(juce::roundToInt(scale.getValue() * 100.0)) + "%",
                       getWidth() - 96, 53, 80, 26, juce::Justification::centredRight);
        }
        void resized() override
        {
            scale.setBounds(16, 79, getWidth() - 32, 36);
           #if LOUDNESS_PROFILE
            copyTimings.setBounds(16, getHeight() - 56, 128, 40);
           #endif
            dismiss.setBounds(getWidth() - 112, getHeight() - 56, 96, 40);
        }
    private:
        const Fonts& fonts;
        ButtonLookAndFeel buttonLookAndFeel;
    public:
        juce::Slider scale;
        juce::TextButton dismiss { "Done" };
       #if LOUDNESS_PROFILE
        juce::TextButton copyTimings { "Copy timings" };
       #endif
    };
    Dialog dialog;
};
}
