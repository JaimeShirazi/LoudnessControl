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
    std::function<void(dsp::DspVersion)> onDspVersionChanged;
    std::function<void()> onDismiss, onLiveChange;

    explicit SettingsOverlay(const Fonts& fonts)
        : dialog(fonts)
    {
        addAndMakeVisible(dialog);
        ControlHelp::describe(dialog.scale, helpText::scale);
        ControlHelp::describe(dialog.done, helpText::doneSettings);
        ControlHelp::describe(dialog.revert, helpText::revertSettings);
       #if LOUDNESS_PROFILE
        ControlHelp::describe(dialog.copyTimings, helpText::timings);
       #endif
        const auto update = [this] { applyGuiControls(); };
        for (auto* slider : { &dialog.scale, &dialog.historyDuration })
        {
            slider->onDragStart = [this] { dragging = true; };
            slider->onDragEnd = [this]
            {
                dragging = false;
                UiPreferences::flushGuiSettings();
            };
            slider->onValueChange = update;
        }
        dialog.simpleGui.onClick = update;
        dialog.language.onChange = update;
        dialog.dspVersion.onChange = [this]
        {
            if (onDspVersionChanged)
                onDspVersionChanged(static_cast<dsp::DspVersion>(dialog.dspVersion.getSelectedId()));
        };
        dialog.done.onClick = [this] { if (onDismiss) onDismiss(); };
        dialog.revert.onClick = [this]
        {
            UiPreferences::saveGuiSettings(applied, baseline);
            applied = baseline;
            if (storedDspId != baselineDspId && onDspVersionChanged)
                onDspVersionChanged(static_cast<dsp::DspVersion>(baselineDspId));
            loadGuiControls();
            if (onLiveChange) onLiveChange();
        };
        setWantsKeyboardFocus(true);
    }

    void setDspVersions(dsp::DspVersionSelection selection)
    {
        auto& combo = dialog.dspVersion;
        storedDspId = static_cast<int>(dsp::versionId(selection.current));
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
        combo.setSelectedId(storedDspId, juce::dontSendNotification);
    }

    void refreshLanguage() { dialog.refreshLanguage(); }

    void syncLanguageChoice()
    {
        applied.language = UiPreferences::language();
        dialog.language.setSelectedId(static_cast<int>(applied.language), juce::dontSendNotification);
    }

    void refreshUserSettings()
    {
        UiPreferences::refresh();
        baseline = applied = UiPreferences::readGuiSettings();
        baselineDspId = storedDspId;
        loadGuiControls();
    }

    void loadGuiControls()
    {
        dialog.scale.setValue(baseline.scale, juce::dontSendNotification);
        dialog.historyDuration.setValue(baseline.history, juce::dontSendNotification);
        dialog.simpleGui.setToggleState(baseline.simple, juce::dontSendNotification);
        dialog.language.setSelectedId(static_cast<int>(baseline.language), juce::dontSendNotification);
        dialog.dspVersion.setSelectedId(storedDspId, juce::dontSendNotification);
        dialog.repaint();
    }

   #if LOUDNESS_PROFILE
    void setTimingExport(std::function<void()> copy) { dialog.copyTimings.onClick = std::move(copy); }
   #endif

    void focusDone() { dialog.done.grabKeyboardFocus(); }

   #if JUCE_WINDOWS || JUCE_MAC
    void bindUpdates(std::function<void(bool)> automatic, std::function<void()> check)
    {
        dialog.automaticUpdates.setVisible(true);
        dialog.checkNow.setVisible(true);
        dialog.updateStatus.setVisible(true);
        dialog.automaticUpdates.onClick = [this, callback = std::move(automatic)]
        {
            callback(dialog.automaticUpdates.getToggleState());
        };
        dialog.checkNow.onClick = std::move(check);
        resized();
    }

    void refreshUpdates(bool automatic, bool inFlight, const juce::String& status)
    {
        dialog.automaticUpdates.setToggleState(automatic, juce::dontSendNotification);
        dialog.checkNow.setEnabled(!inFlight);
        dialog.updateStatus.setText(status, juce::dontSendNotification);
    }
   #endif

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
        constexpr float w = 400.0f;
        const auto h = static_cast<float>(dialog.preferredHeight());
        const auto scale = juce::jmin(1.5f, juce::jmin(getWidth() / (w + 16.0f),
                                                       getHeight() / (h + 16.0f)));
        if (scale <= 0.0f) return;
        dialog.setBounds(0, 0, static_cast<int>(w), static_cast<int>(h));
        dialog.setTransform(juce::AffineTransform::scale(scale).translated(
            (getWidth() - w * scale) * 0.5f, (getHeight() - h * scale) * 0.5f));
    }

private:
    void applyGuiControls()
    {
        const UiPreferences::GuiSettings edited { dialog.scale.getValue(), dialog.historyDuration.getValue(),
            dialog.simpleGui.getToggleState(), static_cast<UiLanguage>(dialog.language.getSelectedId()) };
        UiPreferences::saveGuiSettings(applied, edited, !dragging);
        applied = edited;
        dialog.repaint();
        if (onLiveChange) onLiveChange();
    }

    class Dialog final : public juce::Component
    {
    public:
        static constexpr int titleSize = 32, sectionSize = 22;
        static constexpr int titleY = 8, titleHeight = 40, sectionHeight = 23, rowHeight = 30;
        static constexpr int instanceY = titleY + titleHeight + titleSize / 4;
        static constexpr int versionY = instanceY + sectionHeight + sectionSize / 2;
        static constexpr int dividerY = versionY + rowHeight + sectionSize / 2;
        static constexpr int sharedY = dividerY + 1 + sectionSize / 2;
        static constexpr int guiY = sharedY + sectionHeight + sectionSize / 2 + 10; // Room for the legend.
        static constexpr int languageY = guiY + 90;
        static constexpr int footerHeight = 74, buttonAreaHeight = 56;
        static constexpr int noticeDividerY = languageY + rowHeight + 12;
        static constexpr int height = noticeDividerY + footerHeight + buttonAreaHeight;

        int preferredHeight() const
        {
           #if JUCE_WINDOWS || JUCE_MAC
            if (automaticUpdates.isVisible()) return height + 62;
           #endif
            return height;
        }

        explicit Dialog(const Fonts& f) : fonts(f)
        {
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
            historyDuration.setSliderStyle(juce::Slider::LinearHorizontal);
            historyDuration.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            historyDuration.setRange(UiPreferences::minimumHistorySeconds, UiPreferences::maximumHistorySeconds, 0.1);
            historyDuration.setValue(UiPreferences::historySeconds(), juce::dontSendNotification);
            historyDuration.textFromValueFunction = [](double seconds) { return trValue(text::secondsFormat, juce::String(seconds, 1)); };
            historyDuration.setColour(juce::Slider::trackColourId, colours::target);
            historyDuration.setColour(juce::Slider::backgroundColourId, colours::track);
            historyDuration.setColour(juce::Slider::thumbColourId, colours::text);
            historyDuration.setWantsKeyboardFocus(true);
            addAndMakeVisible(historyDuration);
            const auto setupMenu = [this](juce::ComboBox& combo)
            {
                combo.setColour(juce::ComboBox::backgroundColourId, colours::plot);
                combo.setColour(juce::ComboBox::outlineColourId, colours::border);
                combo.setColour(juce::ComboBox::textColourId, colours::text);
                combo.setColour(juce::ComboBox::arrowColourId, colours::text);
                addAndMakeVisible(combo);
            };
            setupMenu(dspVersion);
            setupMenu(language);
            dspVersion.setComponentID(EditorLookAndFeel::versionMenuId);
            language.setComponentID(EditorLookAndFeel::languageMenuId);
            simpleGui.setColour(juce::ToggleButton::textColourId, colours::text);
            simpleGui.setColour(juce::ToggleButton::tickColourId, colours::target);
            addAndMakeVisible(simpleGui);
            for (auto* button : { &revert, &done })
            {
                button->setColour(juce::TextButton::buttonColourId, colours::track);
                button->setColour(juce::TextButton::textColourOffId, colours::text);
                button->setWantsKeyboardFocus(true);
                addAndMakeVisible(*button);
            }
           #if JUCE_WINDOWS || JUCE_MAC
            automaticUpdates.setColour(juce::ToggleButton::textColourId, colours::text);
            automaticUpdates.setColour(juce::ToggleButton::tickColourId, colours::target);
            checkNow.setColour(juce::TextButton::buttonColourId, colours::track);
            checkNow.setColour(juce::TextButton::textColourOffId, colours::text);
            updateStatus.setColour(juce::Label::textColourId, colours::text);
            addChildComponent(automaticUpdates);
            addChildComponent(checkNow);
            addChildComponent(updateStatus);
           #endif
           #if LOUDNESS_PROFILE
            addAndMakeVisible(copyTimings);
           #endif
            refreshLanguage();
        }

        void refreshLanguage()
        {
            const auto identify = [](juce::Component& control, const char* key)
            {
                control.setName(tr(key));
                control.setTitle(control.getName());
            };
            identify(scale, text::uiScale);
            identify(historyDuration, text::history);
            identify(language, text::language);
            identify(dspVersion, text::dspVersion);
            identify(simpleGui, text::simpleGui);
            language.clear(juce::dontSendNotification);
            language.addItem(tr(text::sameAsSystem), static_cast<int>(UiLanguage::system));
            for (const auto& option : languageOptions())
                language.addItem(option.nativeName, static_cast<int>(option.id));
            language.setSelectedId(static_cast<int>(UiPreferences::language()), juce::dontSendNotification);
            language.resized();
            dspVersion.resized();
            simpleGui.setButtonText(tr(text::simple));
            revert.setButtonText(tr(text::revert));
            done.setButtonText(tr(text::done));
           #if JUCE_WINDOWS || JUCE_MAC
            identify(automaticUpdates, text::automaticUpdates);
            automaticUpdates.setButtonText(tr(text::automaticUpdates));
            checkNow.setButtonText(tr(text::checkNow));
            updateStatus.setFont(fonts.make(16.0f));
           #endif
           #if LOUDNESS_PROFILE
            copyTimings.setButtonText(tr(text::copyTimings));
           #endif
            repaint();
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
            g.drawText(tr(text::scale), 126, guiY + 15, 46, 24, juce::Justification::centredLeft);
            g.setFont(fonts.make(17.0f, Fonts::Style::numeric));
            g.drawText(trValue(text::percentFormat, juce::String(juce::roundToInt(scale.getValue() * 100.0))),
                       getWidth() - 76, guiY + 15, 48, 24, juce::Justification::centredRight);
            g.setFont(legendFont);
            g.drawFittedText(tr(text::history), 28, guiY + 47, 60, 24, juce::Justification::centredLeft, 1);
            g.setFont(fonts.make(17.0f, Fonts::Style::numeric));
            g.drawText(historyDuration.getTextFromValue(historyDuration.getValue()),
                       getWidth() - 92, guiY + 47, 64, 24, juce::Justification::centredRight);

            const auto noticeY = getHeight() - buttonAreaHeight - footerHeight;
            g.setColour(colours::display(colours::border));
            g.drawHorizontalLine(noticeY, 16.0f, static_cast<float>(getWidth() - 16));
            g.setColour(colours::text.withAlpha(0.56f));
            g.setFont(fonts.make(14.0f));
            g.drawText(tr(text::copyrightNotice),
                       16, noticeY + 6, getWidth() - 32, 18, juce::Justification::centredLeft);
            g.drawFittedText(tr(text::reportIssues).replace("{email}", JucePlugin_ManufacturerEmail),
                             16, noticeY + 24, getWidth() - 32, 46, juce::Justification::topLeft, 3, 1.0f);
        }
        void resized() override
        {
            dspVersion.setBounds(132, versionY, getWidth() - 148, rowHeight);
            scale.setBounds(173, guiY + 14, getWidth() - 251, 26);
            simpleGui.setBounds(28, guiY + 12, 70, 30);
            historyDuration.setBounds(91, guiY + 46, getWidth() - 185, 26);
            language.setBounds(132, languageY, getWidth() - 148, rowHeight);
           #if JUCE_WINDOWS || JUCE_MAC
            automaticUpdates.setBounds(16, languageY + 36, getWidth() - 143, rowHeight);
            checkNow.setBounds(getWidth() - 120, languageY + 36, 104, rowHeight);
            updateStatus.setBounds(16, languageY + 67, getWidth() - 32, 24);
           #endif
           #if LOUDNESS_PROFILE
            copyTimings.setBounds(16, getHeight() - buttonAreaHeight, 128, 40);
           #endif
            revert.setBounds(getWidth() - 216, getHeight() - buttonAreaHeight, 96, 40);
            done.setBounds(getWidth() - 112, getHeight() - buttonAreaHeight, 96, 40);
        }
    private:
        const Fonts& fonts;
    public:
        juce::Slider scale, historyDuration;
        juce::ComboBox dspVersion, language;
       #if JUCE_WINDOWS || JUCE_MAC
        juce::ToggleButton automaticUpdates;
        juce::TextButton checkNow;
        juce::Label updateStatus;
       #endif
        juce::ToggleButton simpleGui;
        juce::TextButton revert, done;
       #if LOUDNESS_PROFILE
        juce::TextButton copyTimings;
       #endif
    };
    Dialog dialog;
    UiPreferences::GuiSettings baseline {}, applied {};
    int storedDspId = 0, baselineDspId = 0;
    bool dragging = false;
};
}
