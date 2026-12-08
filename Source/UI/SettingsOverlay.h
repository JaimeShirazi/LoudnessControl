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
    std::function<void(double)> onHistoryChanged;
    std::function<void()> onSimpleGuiChanged;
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
        dialog.scale.onDragStart = [this] { draggingScale = true; };
        dialog.scale.onDragEnd = [this]
        {
            draggingScale = false;
            UiPreferences::setGuiScale(dialog.scale.getValue());
        };
        dialog.scale.onValueChange = [this]
        {
            dialog.repaint();
            if (!draggingScale) UiPreferences::setGuiScale(dialog.scale.getValue());
            if (onScaleChanged) onScaleChanged(dialog.scale.getValue());
        };
        dialog.dismiss.onClick = [this] { if (onDismiss) onDismiss(); };
        dialog.dspVersion.onChange = [this]
        {
            if (onDspVersionChanged)
                onDspVersionChanged(static_cast<dsp::DspVersion>(dialog.dspVersion.getSelectedId()));
        };
        dialog.simpleGui.onClick = [this]
        {
            UiPreferences::setSimpleGui(dialog.simpleGui.getToggleState());
            if (onSimpleGuiChanged) onSimpleGuiChanged();
        };
        dialog.historyDuration.onDragStart = [this] { draggingHistory = true; };
        dialog.historyDuration.onDragEnd = [this]
        {
            draggingHistory = false;
            UiPreferences::setHistorySeconds(dialog.historyDuration.getValue());
        };
        dialog.historyDuration.onValueChange = [this]
        {
            const auto seconds = dialog.historyDuration.getValue();
            if (!draggingHistory) UiPreferences::setHistorySeconds(seconds);
            if (onHistoryChanged) onHistoryChanged(seconds);
            dialog.repaint();
        };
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

    bool isDraggingScale() const noexcept { return draggingScale; }
    bool isDraggingHistory() const noexcept { return draggingHistory; }

    void setHistorySeconds(double seconds)
    {
        if (dialog.historyDuration.getValue() == seconds) return;
        dialog.historyDuration.setValue(seconds, juce::dontSendNotification);
        dialog.repaint();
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
        constexpr float w = 400.0f, h = static_cast<float>(Dialog::height);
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
        static constexpr int titleSize = 32, sectionSize = 22;
        static constexpr int titleY = 8, titleHeight = 40, sectionHeight = 23, rowHeight = 30;
        static constexpr int instanceY = titleY + titleHeight + titleSize / 4;
        static constexpr int versionY = instanceY + sectionHeight + sectionSize / 2;
        static constexpr int dividerY = versionY + rowHeight + sectionSize / 2;
        static constexpr int sharedY = dividerY + 1 + sectionSize / 2;
        static constexpr int guiY = sharedY + sectionHeight + sectionSize / 2 + 10; // Room for the legend.
        static constexpr int languageY = guiY + 90;
        static constexpr int height = languageY + 94;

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
            historyDuration.setName(tr(text::history));
            historyDuration.setTitle(tr(text::history));
            historyDuration.setSliderStyle(juce::Slider::LinearHorizontal);
            historyDuration.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            historyDuration.setRange(UiPreferences::minimumHistorySeconds, UiPreferences::maximumHistorySeconds, 0.1);
            historyDuration.setValue(UiPreferences::historySeconds(), juce::dontSendNotification);
            historyDuration.textFromValueFunction = [](double seconds) { return juce::String(seconds, 1) + " s"; };
            historyDuration.setColour(juce::Slider::trackColourId, colours::target);
            historyDuration.setColour(juce::Slider::backgroundColourId, colours::track);
            historyDuration.setColour(juce::Slider::thumbColourId, colours::text);
            historyDuration.setWantsKeyboardFocus(true);
            addAndMakeVisible(historyDuration);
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
            simpleGui.setTitle(tr(text::simpleGui));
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
            g.setColour(colours::display(colours::panel));
            g.fillRoundedRectangle(bounds, 8.0f);
            g.setColour(colours::display(colours::border));
            g.drawRoundedRectangle(bounds, 8.0f, 1.0f);
            g.setColour(colours::text);
            g.setFont(fonts.make(static_cast<float>(titleSize)));
            g.drawText(tr(text::settings), 16, titleY, getWidth() - 32, titleHeight, juce::Justification::centredLeft);
            g.setFont(fonts.make(static_cast<float>(sectionSize)));
            g.setColour(colours::neutral);
            g.drawText(tr(text::thisInstance), 16, instanceY, getWidth() - 32, sectionHeight, juce::Justification::centredLeft);
            g.drawText(tr(text::allInstances), 16, sharedY, getWidth() - 32, sectionHeight, juce::Justification::centredLeft);
            g.setColour(colours::display(colours::border));
            g.drawHorizontalLine(dividerY, 16.0f, static_cast<float>(getWidth() - 16));
            const auto legend = tr(text::gui);
            const auto legendFont = fonts.make(17.0f);
            const int legendWidth = juce::GlyphArrangement::getStringWidthInt(legendFont, legend);
            {
                juce::Graphics::ScopedSaveState state(g);
                g.excludeClipRegion({ 26, guiY - 5, legendWidth + 10, 10 });
                g.drawRoundedRectangle(16.5f, guiY + 0.5f, static_cast<float>(getWidth() - 33), 79.0f, 7.0f, 1.0f);
            }
            g.setColour(colours::text);
            g.setFont(legendFont);
            g.drawText(legend, 31, guiY - 10, legendWidth + 2, 21, juce::Justification::centredLeft);
            g.drawText(tr(text::dspVersion), 16, versionY, 114, rowHeight, juce::Justification::centredLeft);
            g.drawText(tr(text::language), 16, languageY, 114, rowHeight, juce::Justification::centredLeft);
            g.drawText(tr(text::scale), 28, guiY + 15, 46, 24, juce::Justification::centredLeft);
            g.drawText(juce::String(juce::roundToInt(scale.getValue() * 100.0)) + "%",
                       getWidth() - 152, guiY + 15, 48, 24, juce::Justification::centredRight);
            g.drawText(tr(text::history), 28, guiY + 47, 60, 24, juce::Justification::centredLeft);
            g.drawText(historyDuration.getTextFromValue(historyDuration.getValue()),
                       getWidth() - 92, guiY + 47, 64, 24, juce::Justification::centredRight);
        }
        void resized() override
        {
            dspVersion.setBounds(132, versionY, getWidth() - 148, rowHeight);
            scale.setBounds(77, guiY + 14, getWidth() - 232, 26);
            simpleGui.setBounds(getWidth() - 94, guiY + 12, 66, 30);
            historyDuration.setBounds(91, guiY + 46, getWidth() - 185, 26);
            language.setBounds(132, languageY, getWidth() - 148, rowHeight);
           #if LOUDNESS_PROFILE
            copyTimings.setBounds(16, getHeight() - 56, 128, 40);
           #endif
            dismiss.setBounds(getWidth() - 112, getHeight() - 56, 96, 40);
        }
    private:
        const Fonts& fonts;
        ButtonLookAndFeel buttonLookAndFeel;
    public:
        juce::Slider scale, historyDuration;
        juce::ComboBox dspVersion, language;
        juce::ToggleButton simpleGui { tr(text::simple) };
        juce::TextButton dismiss { tr(text::done) };
       #if LOUDNESS_PROFILE
        juce::TextButton copyTimings { tr(text::copyTimings) };
       #endif
    };
    Dialog dialog;
    bool draggingScale = false, draggingHistory = false;
};
}
