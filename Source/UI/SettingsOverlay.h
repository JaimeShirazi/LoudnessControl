#pragma once

#include "ControlHelp.h"
#include "../DSP/DspVersion.h"
#include <functional>

namespace loudness::ui
{
class SettingsOverlay : public juce::Component
{
public:
    static constexpr double minimumScale = 0.5, maximumScale = 1.75;
    std::function<void(double)> onScaleChanged;
    std::function<void(dsp::DspVersion)> onDspVersionChanged;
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
        dialog.dspVersion.onChange = [this]
        {
            if (onDspVersionChanged)
                onDspVersionChanged(static_cast<dsp::DspVersion>(dialog.dspVersion.getSelectedId()));
        };
        dialog.simpleGui.onClick = [this] { UiPreferences::setSimpleGui(dialog.simpleGui.getToggleState()); };
        dialog.language.onChange = [this]
        {
            UiPreferences::setLanguage(static_cast<UiLanguage>(dialog.language.getSelectedId()));
        };
        setWantsKeyboardFocus(true);
    }

    void setDspVersions(dsp::DspVersionSelection selection)
    {
        auto& combo = dialog.dspVersion;
        combo.clear(juce::dontSendNotification);
        for (auto version : dsp::dspVersions)
        {
            const auto id = dsp::versionId(version);
            auto label = juce::String(id >> 8) + "-" + juce::String(id & 0xff);
            if (version == dsp::latestDspVersion && version == selection.previous)
                label += tr(text::latestPrevious);
            else if (version == dsp::latestDspVersion) label += tr(text::latest);
            else if (version == selection.previous) label += tr(text::previous);
            combo.addItem(label, static_cast<int>(id));
        }
        combo.setSelectedId(static_cast<int>(dsp::versionId(selection.current)), juce::dontSendNotification);
    }

    void refreshUserSettings()
    {
        UiPreferences::refresh();
        dialog.simpleGui.setToggleState(UiPreferences::simpleGui(), juce::dontSendNotification);
        dialog.language.setSelectedId(static_cast<int>(UiPreferences::language()), juce::dontSendNotification);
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
        constexpr float w = 400.0f, h = 322.0f;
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
            juce::Font getComboBoxFont(juce::ComboBox&) override { return fonts.make(16.0f); }
        private:
            const Fonts& fonts;
        };
    public:
        explicit Dialog(const Fonts& f) : fonts(f), buttonLookAndFeel(f)
        {
            scale.setName(tr(text::uiScale));
            scale.setTitle(tr(text::uiScale));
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
            const auto setupMenu = [this](juce::ComboBox& combo, const juce::String& label)
            {
                combo.setName(label);
                combo.setTitle(label);
                combo.setLookAndFeel(&buttonLookAndFeel);
                combo.setColour(juce::ComboBox::backgroundColourId, colours::plot);
                combo.setColour(juce::ComboBox::outlineColourId, colours::border);
                combo.setColour(juce::ComboBox::textColourId, colours::text);
                combo.setColour(juce::ComboBox::arrowColourId, colours::text);
                addAndMakeVisible(combo);
            };
            setupMenu(dspVersion, tr(text::dspVersion));
            setupMenu(language, tr(text::language));
            language.addItem(tr(text::sameAsSystem), static_cast<int>(UiLanguage::system));
            language.addItem(tr(text::english), static_cast<int>(UiLanguage::english));
            language.setSelectedId(static_cast<int>(UiPreferences::language()), juce::dontSendNotification);
            simpleGui.setColour(juce::ToggleButton::textColourId, colours::text);
            simpleGui.setColour(juce::ToggleButton::tickColourId, colours::target);
            addAndMakeVisible(simpleGui);
            dismiss.setLookAndFeel(&buttonLookAndFeel);
            dismiss.setColour(juce::TextButton::buttonColourId, colours::track);
            dismiss.setColour(juce::TextButton::textColourOffId, colours::text);
            dismiss.setWantsKeyboardFocus(true);
            addAndMakeVisible(dismiss);
           #if LOUDNESS_PROFILE
            addAndMakeVisible(copyTimings);
           #endif
        }
        ~Dialog() override
        {
            dspVersion.setLookAndFeel(nullptr);
            language.setLookAndFeel(nullptr);
            dismiss.setLookAndFeel(nullptr);
        }

        void paint(juce::Graphics& g) override
        {
            auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(colours::panel);
            g.fillRoundedRectangle(bounds, 8.0f);
            g.setColour(colours::border);
            g.drawRoundedRectangle(bounds, 8.0f, 1.0f);
            g.setColour(colours::text);
            g.setFont(fonts.make(24.0f));
            g.drawText(tr(text::settings), 16, 12, getWidth() - 32, 32, juce::Justification::centredLeft);
            g.setFont(fonts.make(17.0f));
            g.setColour(colours::neutral);
            g.drawText(tr(text::thisInstance), 16, 46, getWidth() - 32, 23, juce::Justification::centredLeft);
            g.drawText(tr(text::allInstances), 16, 166, getWidth() - 32, 23, juce::Justification::centredLeft);
            g.setColour(colours::border);
            g.drawHorizontalLine(162, 16.0f, static_cast<float>(getWidth() - 16));
            g.setColour(colours::text);
            g.drawText(tr(text::dspVersion), 16, 74, 114, 30, juce::Justification::centredLeft);
            g.drawText(tr(text::language), 16, 228, 114, 30, juce::Justification::centredLeft);
            g.drawText(tr(text::uiScale), 16, 110, 160, 22, juce::Justification::centredLeft);
            g.drawText(juce::String(juce::roundToInt(scale.getValue() * 100.0)) + "%",
                       getWidth() - 96, 110, 80, 22, juce::Justification::centredRight);
        }
        void resized() override
        {
            dspVersion.setBounds(132, 74, getWidth() - 148, 30);
            scale.setBounds(16, 130, getWidth() - 32, 29);
            simpleGui.setBounds(16, 191, getWidth() - 32, 30);
            language.setBounds(132, 228, getWidth() - 148, 30);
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
        juce::ComboBox dspVersion, language;
        juce::ToggleButton simpleGui { tr(text::simpleGui) };
        juce::TextButton dismiss { tr(text::done) };
       #if LOUDNESS_PROFILE
        juce::TextButton copyTimings { tr(text::copyTimings) };
       #endif
    };
    Dialog dialog;
};
}
