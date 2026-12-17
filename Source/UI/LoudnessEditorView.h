#pragma once

#include "../Parameters.h"
#include "AnchoredBubble.h"
#include "ControlGroup.h"
#include "ControlHelp.h"
#include "TitleGroup.h"
#include "HistoryView.h"
#include "SpectralView.h"
#include "ImagingView.h"
#include "LayoutScale.h"
#include "SettingsOverlay.h"
#include "PresetBrowser.h"
#include "ReleaseUpdates.h"
#include "ValueDial.h"
#include <array>
#include <memory>
#include <optional>

namespace loudness::ui
{
class LoudnessEditorView : public EditorRenderRoot, private juce::Timer
{
public:
    using DialId = parameters::DialId;

    // Sizes are logical UI units. Change these to adjust the layout, not the scale formula.
    struct Layout
    {
        int sideWidth = 224;
        int centreMinWidth = 420;
        int padding = 8;
        int gap = 8;
        int largeDialHeight = 226;
        int smallDialHeight = 94;
    };

    explicit LoudnessEditorView(juce::AudioProcessorValueTreeState& state,
                                dsp::HistoryQueue& historyQueue,
                                Fonts fontsToUse = {}, juce::String version = JucePlugin_VersionString)
        : LoudnessEditorView(state, historyQueue, std::move(fontsToUse), std::move(version), Layout{}) {}

    LoudnessEditorView(juce::AudioProcessorValueTreeState& state,
                       dsp::HistoryQueue& historyQueue,
                       Fonts fontsToUse, juce::String version, Layout layoutToUse)
        : fonts(std::move(fontsToUse)), layout(layoutToUse),
          target(fonts, text::target, dialStyle(DialId::target, ValueDial::Shape::radial, colours::target)),
          speed(fonts, text::speed, dialStyle(DialId::speed, ValueDial::Shape::radial, colours::neutral)),
          downward(fonts, text::downward, dialStyle(DialId::downward, ValueDial::Shape::radial, colours::downward)),
          upward(fonts, text::upward, dialStyle(DialId::upward, ValueDial::Shape::radial, colours::upward)),
          silence(fonts, text::threshold, dialStyle(DialId::silence, ValueDial::Shape::vertical, colours::silence)),
          pregain(fonts, text::pregain, dialStyle(DialId::pregain, ValueDial::Shape::vertical, colours::pregain)),
          limiterTarget(fonts, text::limit, dialStyle(DialId::limiterTarget, ValueDial::Shape::vertical, colours::limiter)),
          silenceCompress(fonts, text::quietGain, dialStyle(DialId::silenceCompress, ValueDial::Shape::vertical, colours::silence)),
          spatialBalance(fonts, text::spatial, dialStyle(DialId::spatialBalance, ValueDial::Shape::vertical, colours::spatial)),
          tonalBalance(fonts, text::tonal, dialStyle(DialId::tonalBalance, ValueDial::Shape::vertical, colours::tonal)),
          titleBar(fonts, text::productTitle, std::move(version), titleStyle(), Fonts::Style::headerBold, Fonts::Style::headerVersion),
          algorithm(fonts, text::algorithm, verticalStyle()),
          compress(fonts, text::compress, verticalStyle()),
          independence(fonts, text::balance, independenceStyle()),
          silenceGroup(fonts, text::silence, silenceStyle()),
          limit(fonts, text::io, limiterStyle()),
          history(fonts, state, historyQueue), imaging(fonts, historyQueue), spectral(fonts, historyQueue),
          presets(fonts), settings(fonts), help(*this, fonts)
    {
        auto& sidechain = target.addHeaderButton({ text::sidechain, icons::keyOff(),
                                                   GroupBase::ButtonMode::latching, false, colours::neutral });
        sidechain.setActiveIcon(icons::key());
        sidechainButton = &sidechain;
        speed.enableSplitOption(text::downwardSpeed, colours::downward, text::upwardSpeed, colours::upward);
        ControlHelp::describe(speed.getSplitButton(), helpText::splitSpeed);
        ControlHelp::describe(speed.half(true), helpText::cutSpeed);
        ControlHelp::describe(speed.half(false), helpText::liftSpeed);
        setLookAndFeel(&editorLookAndFeel);
        setOpaque(true);
        addAndMakeVisible(root);
        juce::Component* const panels[] {
            &titleBar, &algorithm, &compress, &independence, &silenceGroup, &limit, &history, &imaging, &spectral
        };
        for (auto* component : panels)
            root.addAndMakeVisible(*component);
        addChildComponent(settings); // Above the root, initially hidden.
        addChildComponent(help);
        root.addChildComponent(learningOverlay);
        root.addChildComponent(presetLearningTip);
        root.addChildComponent(legacyOverlay);
       #if JUCE_WINDOWS || JUCE_MAC
        addChildComponent(updateConsent);
        root.addChildComponent(updateOverlay);
       #endif

        algorithm.addControl(target, layout.largeDialHeight);
        algorithm.addControl(speed, layout.largeDialHeight);
        compress.addControl(downward, layout.largeDialHeight);
        compress.addControl(upward, layout.largeDialHeight);
        independence.addControl(spatialBalance, layout.smallDialHeight);
        independence.addControl(tonalBalance, layout.smallDialHeight);
        silenceGroup.addControl(silence, layout.smallDialHeight);
        silenceGroup.addControl(silenceCompress, layout.smallDialHeight);
        pregain.setDragRange(-parameters::pregainWorkingLimit, parameters::pregainWorkingLimit);
        limit.addControl(pregain, layout.smallDialHeight);
        limit.addControl(limiterTarget, layout.smallDialHeight);

        for (std::size_t i = 0; i < parameters::dials.size(); ++i)
        {
            if (i == static_cast<size_t>(DialId::wetMix) || i == static_cast<size_t>(DialId::limiterSpeed)) continue;
            const auto& spec = parameters::dials[i];
            auto& dial = getDial(static_cast<DialId>(i));
            ControlHelp::describe(dial, helpText::dials[i]);
            dial.setRange(spec.minimum, spec.maximum, 0.0);
            // The attachment sets the current value, range and double-click default.
            dialAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                state, spec.id, dial.getSlider());
        }
        const auto refresh = [this] { refreshDependentControls(); };
        getSilenceButton().bindAmount(*state.getParameter(parameters::spec(parameters::ToggleId::silenceEnabled).id),
                                      parameters::spec(parameters::ToggleId::silenceEnabled).nameKey, refresh);
        attachToggle(state, parameters::ToggleId::silenceCompressLinked, getSilenceLinkButton());
        getPowerButton().bindAmount(*state.getParameter(parameters::spec(DialId::wetMix).id),
                                      parameters::spec(DialId::wetMix).nameKey);
        getLimiterButton().bindAmount(*state.getParameter(parameters::spec(parameters::ToggleId::limiterEnabled).id),
                                      parameters::spec(parameters::ToggleId::limiterEnabled).nameKey, refresh);

        if (state.getParameter(parameters::spec(parameters::ToggleId::sidechain).id) != nullptr)
            attachToggle(state, parameters::ToggleId::sidechain, *sidechainButton);
        auto& wand = *independence.getRightButton();
        if constexpr (dsp::tuning::enableTonalExpansion)
        {
            wand.bindAmount(*state.getParameter(parameters::spec(parameters::ToggleId::tonalExpansion).id),
                            parameters::spec(parameters::ToggleId::tonalExpansion).nameKey);
        }
        else
        {
            wand.setToggleState(false, juce::dontSendNotification);
            wand.setEnabled(false);
        }
        ControlHelp::describe(wand, helpText::generator);
        ControlHelp::describe(getDeltaButton(), helpText::delta);
        ControlHelp::describe(getHelpButton(), helpText::help);
        auto& legacy = *titleBar.getRightButton(legacyButtonIndex);
        legacy.setSimpleTextScale(PresetBrowser::simpleScale);
        legacy.setClickingTogglesState(false);
        legacy.setDescription(tr(text::legacyHelp));
        legacy.onHover = [this, button = &legacy](bool hovering)
        {
            if (hovering) legacyOverlay.show(*button, tr(text::legacyHelp));
            else legacyOverlay.setVisible(false);
        };
        legacy.onClick = [this]
        {
            legacyOverlay.setVisible(false);
            if (settings.onDspVersionChanged) settings.onDspVersionChanged(dsp::latestDspVersion);
        };
        titleBar.setRightButtonVisible(legacyButtonIndex, false);
        ControlHelp::describe(*sidechainButton, helpText::sidechain);
        ControlHelp::describe(getSettingsButton(), helpText::settings);
        ControlHelp::describe(getSilenceButton(), helpText::silence);
        ControlHelp::describe(getSilenceLinkButton(), helpText::silenceLink);
        ControlHelp::describe(getLimiterButton(), helpText::limiter);
        ControlHelp::describe(getPregainLearningButton(), helpText::pregainLearning);
        ControlHelp::describe(getPowerButton(), text::powerHelp);
        ControlHelp::describe(history, helpText::history);
        ControlHelp::describe(imaging, helpText::imaging);
        ControlHelp::describe(spectral, helpText::spectrum);
        getHelpButton().onClick = [this] { help.enableHelp(getHelpButton().getToggleState(), getHelpButton()); };

        // Silence Compress remains a signed percentage internally. Positive
        // values represent a gain in LU relative to the effective threshold.
        silenceCompress.setReadoutMapping(
            [this](double percent) -> ValueDial::Readout
            {
                if (percent < 0.0)
                    return { percent, trUnit("%"), colours::downward };
                const auto gain = getSilenceGainSpan() * (percent * 0.01);
                return { gain, " " + trUnit("LU"), gain > 0.0 ? colours::upward : colours::neutral, true };
            },
            [this](double value, const juce::String& unit) -> std::optional<double>
            {
                // Bare negative numbers are percentages; bare nonnegative
                // numbers are LU. An explicit % always selects raw percentage.
                if (unit == "%" || unit.equalsIgnoreCase(trUnit("%")) || unit.isEmpty())
                    return juce::jlimit(-100.0, 100.0, value);
                if ((!unit.equalsIgnoreCase("LU") && !unit.equalsIgnoreCase(trUnit("LU"))) || value < 0.0)
                    return std::nullopt;

                const auto span = getSilenceGainSpan();
                if (span <= 0.0)
                    return value == 0.0 ? std::optional<double>{ 0.0 } : std::nullopt;
                // Clamp before dividing to keep even very large entries finite.
                return 100.0 * (juce::jlimit(0.0, span, value) / span);
            });

        // Native attachments notify listeners for host playback and state restore too.
        target.onValueChange = [this]
        {
            silence.setUserMaximum(target.getValue());
            silenceCompress.repaint();
        };
        silence.onValueChange = [this] { silenceCompress.repaint(); };
        speed.onValueChange = [this]
        {
            if (cutBinding) cutBinding->refresh();
            if (liftBinding) liftBinding->refresh();
        };
        upward.onValueChange = [this] { refreshLinkedSilenceDisplay(); };

        getSettingsButton().onClick = [this] { showSettings(true); };
        getSilenceLinkButton().onClick = [this] { refreshDependentControls(); };
       #if LOUDNESS_PROFILE
        settings.setTimingExport([&historyQueue] { copyTimings(historyQueue.timings); });
       #endif
        settings.onLiveChange = [this] { syncGuiPreferences(); };
        settings.onDismiss = [this]
        {
            showSettings(false);
            syncGuiPreferences();
        };
        refreshDependentControls();
    }

    ~LoudnessEditorView() override
    {
        setLookAndFeel(nullptr);
        stopTimer();
        // End any open gesture while the parameter attachments still exist.
        speed.half(true).endInteraction();
        speed.half(false).endInteraction();
        for (std::size_t i = 0; i < parameters::dials.size(); ++i)
            if (dialAttachments[i]) getDial(static_cast<DialId>(i)).endInteraction();
    }

   #if JUCE_WINDOWS || JUCE_MAC
    void bindReleaseUpdates(juce::AudioProcessor::WrapperType wrapper)
    {
        updateFormat = ReleaseUpdates::formatFor(wrapper);
        if (updateFormat == nullptr) return;
        auto& button = titleBar.addUpdateButton();
        button.onHover = [this](bool hovering)
        {
            if (const auto release = hovering && updates != nullptr ? updates->availableFor(updateFormat) : std::nullopt)
            {
                juce::StringArray notes;
                const auto bullet = juce::String::fromUTF8("\xe2\x80\xa2 ");
                for (const auto& note : release->notes) notes.add(bullet + note);
                updateOverlay.show(*titleBar.getUpdateButton(), notes.joinIntoString("\n"),
                    tr(text::newVersionFormat).replace("{version}", release->tag), tr(text::clickToUpdate));
            }
            else
                updateOverlay.setVisible(false);
        };
        button.onClick = [this]
        {
            updateOverlay.setVisible(false);
            if (updates != nullptr)
                if (const auto release = updates->availableFor(updateFormat)) ReleaseUpdates::openRelease(release->tag);
        };
        settings.bindUpdates([this](bool enabled)
        {
            updates->setAutomatic(enabled);
            refreshReleaseUpdates();
        }, [this]
        {
            manualCheck = true;
            updates->checkNow();
            refreshReleaseUpdates();
        });
        refreshReleaseUpdates();
    }

    void refreshReleaseUpdates()
    {
        if (updates == nullptr)
        {
            if (updateFormat == nullptr || !isShowing()) return;
            updates = ReleaseUpdates::forEditor();
        }
        const auto state = updates->poll();
        const bool available = updates->availableFor(updateFormat).has_value();
        if (!available) updateOverlay.setVisible(false);
        titleBar.showUpdateButton(available);

        juce::String status;
        if (manualCheck)
        {
            switch (state)
            {
                case ReleaseUpdates::State::checking: status = tr(text::checkingUpdates); break;
                case ReleaseUpdates::State::complete: status = tr(available ? text::updateAvailable : text::noUpdate); break;
                case ReleaseUpdates::State::failed: status = tr(text::checkFailed); break;
                case ReleaseUpdates::State::retryLater: status = tr(text::retryUpdate); break;
                case ReleaseUpdates::State::idle: break;
            }
        }
        settings.refreshUpdates(updates->consent() == ReleaseUpdates::Consent::on,
            state == ReleaseUpdates::State::checking, status);

        if (isShowing() && !settings.isVisible() && updates->claimConsentPrompt())
        {
            updateConsent.show([this](std::optional<bool> enabled)
            {
                if (enabled.has_value())
                    updates->setAutomatic(*enabled);
                getSettingsButton().grabKeyboardFocus();
            });
        }
    }
   #endif

    void bindSpeedControls(const std::array<juce::RangedAudioParameter*, parameters::speedControls.size()>& controls)
    {
        const auto param = [&](parameters::SpeedId id) -> juce::RangedAudioParameter&
        { return *controls[static_cast<std::size_t>(id)]; };
        cutBinding = std::make_unique<SpeedBinding>(param(parameters::SpeedId::cut), speed.half(true), speed);
        liftBinding = std::make_unique<SpeedBinding>(param(parameters::SpeedId::lift), speed.half(false), speed);
        const auto observe = [&](juce::RangedAudioParameter& p, bool& flag)
        {
            auto result = std::make_unique<SpeedParameter>(p, [this, &flag](float v)
            {
                flag = v >= 0.5f;
                refreshSpeedMode();
            });
            result->initialise();
            return result;
        };
        splitAttachment = observe(param(parameters::SpeedId::split), speedSplit);
        speed.getSplitButton().onClick = [this]
        {
            if (!speedSplit) { cutBinding->captureShared(); liftBinding->captureShared(); }
            splitAttachment->set(speedSplit ? 0.0f : 1.0f);
        };
        refreshSpeedMode();
    }

    void bindEditorOnlySidechain(juce::AudioParameterBool& parameter)
    {
        localSidechainAttachment = bindLocalToggle(parameter, *sidechainButton);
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
            case DialId::limiterSpeed: break;
            case DialId::silenceCompress: return silenceCompress;
            case DialId::spatialBalance: return spatialBalance;
            case DialId::tonalBalance: return tonalBalance;
            case DialId::wetMix: break;
        }
        jassertfalse;
        return target;
    }

    GroupBase::HeaderButton& getSilenceButton()    { return *silenceGroup.getLeftButton(); }
    juce::Button& getSilenceLinkButton(){ return *silenceGroup.getRightButton(); }
    GroupBase::HeaderButton& getLimiterButton()    { return *limit.getRightButton(); }
    juce::Button& getPregainLearningButton()       { return *limit.getLeftButton(); }
    void setPregainLearning(bool enabled, std::optional<double> preview, std::optional<float> suggestion)
    {
        auto& button = getPregainLearningButton();
        button.setToggleState(enabled, juce::dontSendNotification);
        pregain.setEnabled(!enabled && !deltaMonitoring);
        pregain.setDisplayOverride(preview);
        if (enabled) learningOverlay.showLearning(limit, button);
        else learningOverlay.showSuggestion(suggestion, silenceGroup, getSilenceButton());
    }
    void bindSilenceSuggestion(std::function<void()> accept, std::function<void()> dismiss)
    {
        learningOverlay.accept.onClick = std::move(accept);
        learningOverlay.dismiss.onClick = std::move(dismiss);
    }
    void bindLearningTarget(std::function<void(double)> changed) { target.onUserValueChange = std::move(changed); }
    GroupBase::HeaderButton& getPowerButton()      { return *titleBar.getLeftButton(powerButtonIndex); }
    juce::Button& getDeltaButton()      { return *titleBar.getLeftButton(deltaButtonIndex); }
    void setMonoOutput(bool mono)
    {
        if (monoOutput == mono) return;
        monoOutput = mono;
        imaging.setVisible(!mono);
        spatialBalance.setEnabled(!mono);
        spatialBalance.setAlpha(mono ? 0.45f : 1.0f);
        ControlHelp::describe(spatialBalance, mono ? helpText::spatialMono
            : helpText::dials[static_cast<std::size_t>(DialId::spatialBalance)]);
        resized();
    }

    void setDeltaMonitoring(bool enabled)
    {
        getDeltaButton().setToggleState(enabled, juce::dontSendNotification);
        if (deltaMonitoring != enabled)
        {
            deltaMonitoring = enabled;
            pregain.setEnabled(!enabled && !getPregainLearningButton().getToggleState());
            pregain.setAlpha(enabled ? 0.45f : 1.0f);
            ControlHelp::describe(pregain, enabled ? helpText::pregainDelta
                : helpText::dials[static_cast<std::size_t>(DialId::pregain)]);
        }
        imaging.setDeltaMonitoring(enabled);
        spectral.setDeltaMonitoring(enabled);
    }
    juce::Button& getHelpButton()       { return *titleBar.getRightButton(helpButtonIndex); }
    juce::Button& getSettingsButton()   { return *titleBar.getRightButton(settingsButtonIndex); }
    
    void refreshDependentControls()
    {
        const bool silenceOn = getSilenceButton().getToggleState();
        const bool silenceCompressEditable = silenceOn && !getSilenceLinkButton().getToggleState();
        const bool limiterOn = getLimiterButton().getToggleState();

        // Never push an effective value into an unrelated automation parameter.
        silence.setUserMaximum(target.getValue());
        silence.setEnabled(silenceOn);
        silence.setAlpha(silenceOn ? 1.0f : 0.45f);
        refreshLinkedSilenceDisplay();
        silenceCompress.setEnabled(silenceCompressEditable);
        silenceCompress.setAlpha(silenceCompressEditable ? 1.0f : 0.45f);
        limiterTarget.setEnabled(limiterOn);
        limiterTarget.setAlpha(limiterOn ? 1.0f : 0.45f);
    }

    double getBaseScale() const { return baseScale; }

    void bindPresets(std::function<juce::String()> capture, std::function<bool(const juce::String&)> restore)
    {
        presets.bind(*titleBar.getRightButton(presetButtonIndex), root, std::move(capture), std::move(restore), [this]
        {
            presetLearningTip.showIfNeeded(limit, getPregainLearningButton());
        });
        auto& previous = *titleBar.getRightButton(previousPresetButtonIndex);
        auto& next = *titleBar.getRightButton(nextPresetButtonIndex);
        previous.onClick = [this] { presets.cycle(false); };
        next.onClick = [this] { presets.cycle(true); };
        ControlHelp::describe(previous, text::previousPreset);
        ControlHelp::describe(next, text::nextPreset);
    }

    // Kept for future standalone work. The shipping editor leaves this bar unmounted.
    void enableVirtualMicBar(std::function<std::vector<DropdownMenu::Row>()> listDevices,
                             std::function<void(bool)> setPreview, std::function<void(bool)> setMic)
    {
        TitleGroup::Style style;
        style.leftButtons = { { text::virtualMic, icons::power(), GroupBase::ButtonMode::latching } };
        style.rightButtons = {
            { text::inputDevice, {}, GroupBase::ButtonMode::instant, false, colours::neutral, 235 },
            { text::preview, {}, GroupBase::ButtonMode::latching }
        };
        virtualMicBar = std::make_unique<TitleGroup>(fonts, text::virtualMic,
            tr(text::latencyUnavailable), std::move(style), Fonts::Style::regular, Fonts::Style::numeric);
        deviceMenu = std::make_unique<DropdownMenu>(fonts);
        root.addAndMakeVisible(*virtualMicBar);
        ControlHelp::describe(*virtualMicBar, text::virtualMicLatencyHelp);
        auto* power = virtualMicBar->getLeftButton(0);
        ControlHelp::describe(*power, text::virtualMicPreview);
        power->onClick = [power, setMic = std::move(setMic)] { setMic(power->getToggleState()); };
        auto& preview = *virtualMicBar->getRightButton(1);
        ControlHelp::describe(preview, text::previewHelp);
        preview.onClick = [setPreview = std::move(setPreview), button = &preview]
        {
            setPreview(button->getToggleState());
        };
        auto& input = *virtualMicBar->getRightButton(0);
        input.setDropdownCaption(tr(text::inputDevice));
        input.onClick = [this, listDevices = std::move(listDevices), button = &input]
        {
            deviceMenu->replaceRows(listDevices());
            deviceMenu->open(*button, root);
        };
        resized();
    }

    void closeDeviceMenu() { if (deviceMenu) deviceMenu->close(); }
    void resetMicButton()
    {
        if (virtualMicBar) virtualMicBar->getLeftButton(0)->setToggleState(false, juce::dontSendNotification);
    }

    void updateVirtualMicBar(const juce::String& device, double milliseconds, bool focused)
    {
        if (!virtualMicBar) return;
        const auto name = device.isNotEmpty() ? device : tr(text::inputDevice);
        if (name != displayedInput)
        {
            displayedInput = name;
            virtualMicBar->getRightButton(0)->setDropdownCaption(name);
        }
        virtualMicBar->setSubtitle(milliseconds >= 0.0
            ? tr(text::latencyFormat).replace("{ms}", juce::String(milliseconds, 1))
            : tr(text::latencyUnavailable));
        const bool frozen = virtualMicBar->getLeftButton(0)->getToggleState() && !focused;
        history.setFrozen(frozen);
        imaging.setFrozen(frozen);
        spectral.setFrozen(frozen);
    }
    void syncGuiPreferences()
    {
        if (preferenceRevision == UiPreferences::revision()) return;
        preferenceRevision = UiPreferences::revision();
        settings.syncLanguageChoice();
        const auto language = resolvedUiLanguage(UiPreferences::language());
        if (language != displayedLanguage)
        {
            displayedLanguage = language;
            for (std::size_t i = 0; i < dialAttachments.size(); ++i)
                if (dialAttachments[i]) getDial(static_cast<DialId>(i)).refreshLanguage();
            for (auto* group : std::array<GroupBase*, 7> {
                     &titleBar, &algorithm, &compress, &independence, &silenceGroup, &limit, virtualMicBar.get() })
                if (group != nullptr) group->refreshLanguage();
            if (deviceMenu) deviceMenu->close();
            presets.refreshLanguage();
            spectral.refreshLanguage();
            learningOverlay.refreshLanguage();
            settings.refreshLanguage();
            if (displayedDspVersions) settings.setDspVersions(*displayedDspVersions);
            titleBar.getRightButton(legacyButtonIndex)->setDescription(tr(text::legacyHelp));
            legacyOverlay.setVisible(false);
           #if JUCE_WINDOWS || JUCE_MAC
            if (auto* button = titleBar.getUpdateButton())
            {
                button->refreshLanguage();
                button->setDescription(tr(text::update));
            }
            updateOverlay.setVisible(false);
           #endif
            ControlHelp::refreshDescriptions(*this);
            resized();
            repaint();
        }
        const auto shared = UiPreferences::guiScale();
        if (std::round(shared * 100.0) / 100.0 != baseScale) setBaseScale(shared);
        history.setHistoryDuration(UiPreferences::historySeconds());
        const bool simple = UiPreferences::simpleGui();
        if (simple == simpleRendering) return;
        simpleRendering = simple;
        backgroundShadows = {};
        if (simple)
        {
            for (auto* group : std::array<GroupBase*, 6> { &titleBar, &algorithm, &compress, &independence, &silenceGroup, &limit })
                group->releaseDecorations();
            if (virtualMicBar) virtualMicBar->releaseDecorations();
            for (std::size_t i = 0; i < dialAttachments.size(); ++i)
                if (dialAttachments[i]) getDial(static_cast<DialId>(i)).releaseDecorations();
        }
        history.refreshRenderingMode();
        imaging.refreshRenderingMode();
        spectral.refreshRenderingMode();
        for (auto* group : { &algorithm, &compress, &independence, &silenceGroup, &limit })
            group->resized();
        titleBar.resized();
        resized();
        if (presets.isVisible()) presets.resized();
        repaint();
    }
    void bindDspVersion(std::function<void(dsp::DspVersion)> select)
    {
        settings.onDspVersionChanged = std::move(select);
    }

    void setDspVersions(dsp::DspVersionSelection choice)
    {
        if (displayedDspVersions == choice) return;
        displayedDspVersions = choice;
        settings.setDspVersions(choice);
        const auto isLegacy = choice.current != dsp::latestDspVersion;
        if (!isLegacy) legacyOverlay.setVisible(false);
        if (titleBar.getRightButton(legacyButtonIndex)->isVisible() != isLegacy)
        {
            titleBar.setRightButtonVisible(legacyButtonIndex, isLegacy);
            resized();
        }
    }
    double getEffectiveScale() const { return effectiveScale; }
    void setBaseScale(double scale)
    {
        baseScale = std::round(100.0 * juce::jlimit(SettingsOverlay::minimumScale,
                                                    SettingsOverlay::maximumScale, scale)) / 100.0;
        resized();
    }

    juce::Point<int> getMinimumLogicalSize() const
    {
        const int leftHeight = algorithm.getPreferredHeight() + independence.getPreferredHeight()
                             + limit.getPreferredHeight() + 2 * layout.gap;
        const int rightHeight = compress.getPreferredHeight() + silenceGroup.getPreferredHeight()
                              + limit.getPreferredHeight() + 2 * layout.gap;
        const int contentWidth = 2 * layout.sideWidth + 2 * layout.gap + layout.centreMinWidth;
        return { 2 * layout.padding + juce::jmax(contentWidth, titleBar.getMinimumWidth()),
                 2 * layout.padding + titleBar.getPreferredHeight() + layout.gap
                    + (virtualMicBar ? virtualMicBar->getPreferredHeight() + layout.gap : 0)
                                  + juce::jmax(leftHeight, rightHeight) };
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(colours::display(colours::background));
        if (liveResize || UiPreferences::simpleGui() || getLocalBounds().isEmpty()) return;
        const auto scale = juce::jmin(g.getInternalContext().getPhysicalPixelScaleFactor(),
                                      2048.0f / juce::jmax(getWidth(), getHeight()));
        const auto width = juce::jmax(1, juce::roundToInt(scale * getWidth()));
        const auto height = juce::jmax(1, juce::roundToInt(scale * getHeight()));
        if (!backgroundShadows.isValid() || backgroundShadows.getWidth() != width
            || backgroundShadows.getHeight() != height)
            rebuildBackgroundShadows(width, height);
        g.drawImage(backgroundShadows, getLocalBounds().toFloat());
    }

    void resized() override
    {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        backgroundShadows = {};
        const auto minimum = getMinimumLogicalSize();
        const auto fit = LayoutScale::calculate(getWidth(), getHeight(), minimum.x, minimum.y, baseScale);
        if (!root.getBounds().isEmpty() && (fit.effective != effectiveScale
            || fit.logicalWidth != root.getWidth() || fit.logicalHeight != root.getHeight()))
        {
            // Some plugin hosts only report new sizes, with no resize-end event.
            startTimer(150);
            setLiveResize(true);
        }
        effectiveScale = fit.effective;
        root.setTransform(juce::AffineTransform::scale(static_cast<float>(effectiveScale)));
        root.setBounds(0, 0, fit.logicalWidth, fit.logicalHeight);

        auto remaining = root.getLocalBounds().reduced(layout.padding);
        titleBar.setBounds(remaining.removeFromTop(titleBar.getPreferredHeight()));
        remaining.removeFromTop(layout.gap);
        if (virtualMicBar)
        {
            virtualMicBar->setBounds(remaining.removeFromBottom(virtualMicBar->getPreferredHeight()));
            remaining.removeFromBottom(layout.gap);
        }
        auto left = remaining.removeFromLeft(layout.sideWidth);
        remaining.removeFromLeft(layout.gap);
        auto right = remaining.removeFromRight(layout.sideWidth);
        remaining.removeFromRight(layout.gap);
        history.setGainLaneHeight(independence.getPreferredHeight());
        history.setBounds(remaining);

        // Both columns stay top-anchored. The history gets the excess height.
        algorithm.setBounds(left.removeFromTop(algorithm.getPreferredHeight()));
        left.removeFromTop(layout.gap);
        independence.setBounds(left.removeFromTop(independence.getPreferredHeight()));
        left.removeFromTop(layout.gap);
        const int displayHeight = limit.getPreferredHeight();
        auto displays = left.removeFromTop(displayHeight);
        if (!monoOutput)
        {
            if (left.getHeight() >= layout.gap + displayHeight)
            {
                imaging.setBounds(displays);
                left.removeFromTop(layout.gap);
                displays = left.removeFromTop(displayHeight);
            }
            else
            {
                imaging.setBounds(displays.removeFromLeft((displays.getWidth() - layout.gap) / 2));
                displays.removeFromLeft(layout.gap);
            }
        }
        spectral.setBounds(displays);
        compress.setBounds(right.removeFromTop(compress.getPreferredHeight()));
        right.removeFromTop(layout.gap);
        silenceGroup.setBounds(right.removeFromTop(silenceGroup.getPreferredHeight()));
        right.removeFromTop(layout.gap);
        limit.setBounds(right.removeFromTop(limit.getPreferredHeight()));
        if (learningOverlay.isVisible())
        {
            if (getPregainLearningButton().getToggleState()) learningOverlay.positionAbove(limit, getPregainLearningButton());
            else learningOverlay.positionAbove(silenceGroup, getSilenceButton());
        }
        if (presetLearningTip.isVisible()) presetLearningTip.positionAbove(limit, getPregainLearningButton());
        if (presets.isVisible()) presets.setBounds(root.getLocalBounds());
        if (deviceMenu && deviceMenu->isVisible()) deviceMenu->setBounds(root.getLocalBounds());
        if (legacyOverlay.isVisible()) legacyOverlay.positionBy(*titleBar.getRightButton(legacyButtonIndex));
       #if JUCE_WINDOWS || JUCE_MAC
        if (updateOverlay.isVisible()) updateOverlay.positionBy(*titleBar.getUpdateButton());
        updateConsent.setBounds(getLocalBounds());
       #endif
        settings.setBounds(getLocalBounds());
        help.updateLayout(effectiveScale);
    }

private:
   #if JUCE_WINDOWS || JUCE_MAC
    class UpdateConsentDialog final : public juce::Component
    {
    public:
        explicit UpdateConsentDialog(const Fonts& f) : fonts(f)
        {
            no.setColour(juce::TextButton::textColourOffId, colours::text);
            yes.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
            addAndMakeVisible(no);
            addAndMakeVisible(yes);
            no.onClick = [this] { dismiss(false); };
            yes.onClick = [this] { dismiss(true); };
            setAlwaysOnTop(true);
            setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        }

        void show(std::function<void(std::optional<bool>)> onDismiss)
        {
            choose = std::move(onDismiss);
            no.setButtonText(tr(text::skipUpdates));
            yes.setButtonText(tr(text::enableUpdates));
            no.setColour(juce::TextButton::buttonColourId, colours::display(colours::track));
            yes.setColour(juce::TextButton::buttonColourId, colours::display(colours::target));
            setVisible(true);
            resized();
            toFront(false);
            no.grabKeyboardFocus();
        }

        void resized() override
        {
            if (!isVisible()) return;
            const auto width = juce::jmin(440, getWidth() - 24);
            if (width <= 2 * padding) return;
            juce::AttributedString message;
            message.setJustification(juce::Justification::centred);
            if (wrapUiTextByCharacter())
                message.setWordWrap(juce::AttributedString::byChar);
            message.append(tr(text::promptForUpdates), fonts.make(20.0f), colours::display(colours::text));
            messageLayout.createLayout(message, static_cast<float>(width - 2 * padding));
            const auto textHeight = static_cast<int>(std::ceil(messageLayout.getHeight()));
            panel = getLocalBounds().withSizeKeepingCentre(width, textHeight + 3 * padding + buttonHeight);
            auto inside = panel.reduced(padding);
            messageBounds = inside.removeFromTop(textHeight);
            auto buttons = inside.removeFromBottom(buttonHeight).withSizeKeepingCentre(192, buttonHeight);
            no.setBounds(buttons.removeFromLeft(90));
            yes.setBounds(buttons.removeFromRight(90));
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(juce::Colours::black.withAlpha(0.68f));
            const auto bounds = panel.toFloat().reduced(0.5f);
            g.setColour(colours::display(colours::panel));
            g.fillRoundedRectangle(bounds, 9.0f);
            g.setColour(colours::display(colours::border));
            g.drawRoundedRectangle(bounds, 9.0f, 1.0f);
            messageLayout.draw(g, messageBounds.toFloat());
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key != juce::KeyPress::escapeKey) return false;
            dismiss(std::nullopt);
            return true;
        }

    private:
        void dismiss(std::optional<bool> enabled)
        {
            setVisible(false);
            choose(enabled);
        }

        static constexpr int padding = 20, buttonHeight = 36;
        const Fonts& fonts;
        juce::TextButton no, yes;
        juce::TextLayout messageLayout;
        juce::Rectangle<int> panel, messageBounds;
        std::function<void(std::optional<bool>)> choose;
    };

   #endif

    class LearningOverlay final : public AnchoredBubble, private juce::Timer
    {
    public:
        explicit LearningOverlay(const Fonts& f) : fonts(f)
        {
            setAccessible(false);
            addChildComponent(accept);
            addChildComponent(dismiss);
            accept.setColour(juce::TextButton::buttonColourId, colours::target);
            accept.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
            dismiss.setColour(juce::TextButton::buttonColourId, colours::track);
            dismiss.setColour(juce::TextButton::textColourOffId, colours::text);
            refreshLanguage();
        }

        void refreshLanguage()
        {
            accept.setButtonText(tr(text::acceptSilence));
            dismiss.setButtonText(tr(text::dismissSilence));
        }

        void showLearning(const juce::Component& panel, const juce::Component& button)
        {
            if (isVisible() && !suggestion) return;
            suggestion.reset();
            setActionsVisible(false);
            positionAbove(panel, button);
            started = juce::Time::getMillisecondCounterHiRes();
            startTimerHz(30);
            setVisible(true);
        }

        void showSuggestion(std::optional<float> cutoff, const juce::Component& panel, const juce::Component& button)
        {
            if (isVisible() == cutoff.has_value() && cutoff == suggestion) return;
            stopTimer();
            suggestion = cutoff;
            setActionsVisible(cutoff.has_value());
            if (cutoff) positionAbove(panel, button);
            setVisible(cutoff.has_value());
        }

        juce::TextButton accept, dismiss;

        void positionAbove(const juce::Component& panel, const juce::Component& button)
        {
            AnchoredBubble::positionAbove(panel, button, getBoxHeight());
        }

        void resized() override
        {
            if (!suggestion) return;
            auto actions = getBodyBounds().reduced(padding);
            actions.removeFromTop(headingHeight + lineHeight + 2 * sectionGap);
            constexpr int gap = 6;
            if (actions.getWidth() <= gap) return;
            accept.setBounds(actions.removeFromLeft((actions.getWidth() - gap) / 2));
            actions.removeFromLeft(gap);
            dismiss.setBounds(actions);
        }

        void paint(juce::Graphics& g) override
        {
            AnchoredBubble::paint(g);

            auto content = getBodyBounds().reduced(padding);
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - started;
            const auto opacity = suggestion ? 1.0f
                : static_cast<float>(0.75 + 0.25 * std::cos(elapsed * juce::MathConstants<double>::twoPi / 1400.0));
            g.setColour(colours::text.withAlpha(opacity));
            g.setFont(fonts.make(30.0f));
            const auto heading = content.removeFromTop(headingHeight).translated(0, suggestion ? 0 : -4);
            g.drawFittedText(tr(suggestion ? text::silenceFound : text::learningPregain), heading, juce::Justification::centredLeft, 1);

            g.setColour(colours::text);
            g.setFont(fonts.make(15.0f));
            if (suggestion)
            {
                content.removeFromTop(sectionGap);
                const auto message = tr(text::silenceSuggestion).replace("{threshold}", juce::String(static_cast<int>(*suggestion)));
                g.drawFittedText(message, content.removeFromTop(lineHeight), juce::Justification::centredLeft, 1, 0.6f);
                return;
            }
            g.drawFittedText(tr(text::stopLearning), content.removeFromTop(lineHeight), juce::Justification::centredLeft, 1, 0.6f);
            g.setColour(colours::text.withAlpha(0.45f));
            const auto warning = tr(text::learningWarningFormat).replace("{warning}", tr(text::learningVolumeWarning));
            g.drawFittedText(warning, content.removeFromTop(lineHeight), juce::Justification::centredLeft, 1, 0.6f);
        }

    private:
        void setActionsVisible(bool visible)
        {
            setInterceptsMouseClicks(false, visible);
            setAccessible(visible);
            accept.setVisible(visible);
            dismiss.setVisible(visible);
        }

        void timerCallback() override
        {
            if (isShowing()) repaint(getLocalBounds().removeFromTop(padding + headingHeight));
        }

        static constexpr int padding = 10, headingHeight = 30, lineHeight = 19;
        static constexpr int sectionGap = 10, actionHeight = 24;

        int getBoxHeight() const noexcept
        {
            return 2 * padding + headingHeight + lineHeight + (suggestion ? 2 * sectionGap + actionHeight : lineHeight);
        }

        const Fonts& fonts;
        std::optional<float> suggestion;
        double started = 0.0;
    };

    class PresetLearningTip final : public AnchoredBubble
    {
    public:
        explicit PresetLearningTip(const Fonts& f) : AnchoredBubble(Style::tip), fonts(f) {}
        ~PresetLearningTip() override { stopListening(); }

        void showIfNeeded(const juce::Component& panel, const juce::Component& button)
        {
            if (tipShowing || UiPreferences::presetLearningTipDismissed()) return;
            positionAbove(panel, button);
            setVisible(true);
            toFront(false);
            tipShowing = listening = true;
            juce::Desktop::getInstance().addGlobalMouseListener(this);
        }

        void positionAbove(const juce::Component& panel, const juce::Component& button)
        {
            juce::AttributedString message;
            message.setJustification(juce::Justification::topLeft);
            if (wrapUiTextByCharacter())
                message.setWordWrap(juce::AttributedString::byChar);
            message.append(tr(text::presetLearningTipBody), fonts.make(16.0f), textColour());
            body.createLayout(message, static_cast<float>(std::max(1, panel.getWidth() - 2 * padding)));
            const int bodyHeight = static_cast<int>(std::ceil(body.getHeight()));
            AnchoredBubble::positionAbove(panel, button, 2 * padding + headingHeight + gap + bodyHeight);
        }

        void paint(juce::Graphics& g) override
        {
            AnchoredBubble::paint(g);
            auto content = getBodyBounds().reduced(padding);
            g.setColour(textColour());
            g.setFont(fonts.make(24.0f));
            g.drawFittedText(tr(text::presetLearningTipTitle), content.removeFromTop(headingHeight),
                             juce::Justification::centredLeft, 1);
            content.removeFromTop(gap);
            body.draw(g, content.toFloat());
        }

    private:
        void mouseDown(const juce::MouseEvent&) override { dismiss(); }
        void mouseDrag(const juce::MouseEvent&) override { dismiss(); }

        void dismiss()
        {
            if (!listening) return;
            stopListening();
            setVisible(false);
            UiPreferences::dismissPresetLearningTip();
        }

        void stopListening()
        {
            if (!listening) return;
            juce::Desktop::getInstance().removeGlobalMouseListener(this);
            tipShowing = listening = false;
        }

        static constexpr int padding = 10, headingHeight = 28, gap = 4;
        inline static bool tipShowing = false;
        const Fonts& fonts;
        juce::TextLayout body;
        bool listening = false;
    };

    class HoverOverlay final : public juce::Component
    {
    public:
        explicit HoverOverlay(const Fonts& f, bool keepSquare = false) : fonts(f), square(keepSquare)
        {
            setInterceptsMouseClicks(false, false);
            setAlwaysOnTop(true);
        }

        void show(const juce::Component& anchor, juce::String message,
                  juce::String heading = {}, juce::String caption = {})
        {
            body = std::move(message);
            title = std::move(heading);
            hint = std::move(caption);
            positionBy(anchor);
            setVisible(true);
            toFront(false);
            repaint();
        }

        void positionBy(const juce::Component& anchor)
        {
            const auto& parent = *getParentComponent();
            const auto available = parent.getLocalBounds().reduced(6);
            const auto button = parent.getLocalArea(&anchor, anchor.getLocalBounds());
            const auto width = juce::jmin(256, available.getWidth(), available.getHeight());
            const auto headerHeight = (hint.isEmpty() ? 0 : 18) + (title.isEmpty() ? 0 : 38);
            juce::AttributedString message;
            if (wrapUiTextByCharacter())
                message.setWordWrap(juce::AttributedString::byChar);
            message.append(body, fonts.make(16.0f), colours::display(colours::text));
            bodyLayout.createLayout(message, static_cast<float>(width - 2 * padding),
                                    static_cast<float>(width - 2 * padding - headerHeight));
            const auto height = square ? width : 2 * padding + headerHeight + juce::roundToInt(std::ceil(bodyLayout.getHeight()));
            setBounds(juce::Rectangle<int>(button.getCentreX() - width / 2, button.getBottom() + 4,
                                           width, height).constrainedWithin(available));
        }

        void paint(juce::Graphics& g) override
        {
            const auto panel = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(colours::display(colours::panel));
            g.fillRoundedRectangle(panel, 9.0f);
            g.setColour(colours::display(colours::border));
            g.drawRoundedRectangle(panel, 9.0f, 1.0f);

            auto content = getLocalBounds().reduced(padding);
            const auto colour = colours::display(colours::text);
            if (hint.isNotEmpty())
            {
                g.setColour(colour.withAlpha(0.65f));
                g.setFont(fonts.make(14.0f));
                g.drawFittedText(hint, content.removeFromTop(18), juce::Justification::centredLeft, 1);
            }
            if (title.isNotEmpty())
            {
                g.setColour(colour);
                g.setFont(fonts.make(24.0f));
                g.drawFittedText(title, content.removeFromTop(30), juce::Justification::centredLeft, 1);
                content.removeFromTop(8);
            }
            bodyLayout.draw(g, content.toFloat());
        }

    private:
        static constexpr int padding = 16;
        const Fonts& fonts;
        const bool square;
        juce::String body, title, hint;
        juce::TextLayout bodyLayout;
    };

    void timerCallback() override
    {
        stopTimer();
        setLiveResize(false);
    }

    void setLiveResize(bool resizing)
    {
        if (liveResize == resizing) return;
        liveResize = resizing;
        history.refreshImageBuffering();
        repaint();
    }

    void rebuildBackgroundShadows(int width, int height)
    {
        juce::Image silhouette(juce::Image::SingleChannel, width, height, true, juce::SoftwareImageType());
        const auto sx = static_cast<float>(width) / getWidth();
        const auto sy = static_cast<float>(height) / getHeight();
        {
            juce::Graphics mask(silhouette);
            mask.addTransform(juce::AffineTransform::scale(sx, sy));
            mask.setColour(juce::Colours::white);
            // A common silhouette needs one blur regardless of panel count.
            for (const auto* group : std::array<const GroupBase*, 7> {
                     &titleBar, &algorithm, &compress, &independence, &silenceGroup, &limit, virtualMicBar.get() })
            {
                if (group == nullptr) continue;
                const auto bounds = getLocalArea(&root, group->getBounds().toFloat()).reduced(0.5f);
                if (!bounds.isEmpty())
                    mask.fillRoundedRectangle(bounds, static_cast<float>(effectiveScale)*GroupBase::outlineRadius());
            }
        }
        backgroundShadows = juce::Image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
        juce::Graphics shadow(backgroundShadows);
        const auto offset = ControlGroup::shadowOffset() * static_cast<float>(effectiveScale);
        juce::DropShadow(juce::Colours::black.withAlpha(0.65f),
                         juce::jmax(1, juce::roundToInt(12.0*effectiveScale*juce::jmin(sx, sy))),
                         { juce::roundToInt(offset.x*sx), juce::roundToInt(offset.y*sy) }).drawForImage(shadow, silhouette);
    }

   #if LOUDNESS_PROFILE
    static void copyTimings(dsp::profile::Trace& trace)
    {
        juce::MemoryOutputStream out;
        out << "rate,samples,callback_us,leveller_hop_us,fft_within_hop_us,limiter_work_us,tiles,long_windows,short_windows,history_sent,history_full\n";
        trace.audio.drain([&](const auto& r)
        {
            out << r.rate << "," << (int) r.samples << "," << r.wallUs << "," << r.hopUs << "," << r.fftUs
                << "," << r.limiterUs << "," << (int) r.tiles << "," << (int) r.longWindows << "," << (int) r.shortWindows
                << "," << (int) r.published << "," << (int) r.droppedHistory << "\n";
        });
        out << "event,work_us,timer_interval_ms,history_drained\n";
        trace.gui.drain([&](const auto& r)
        {
            out << (r.paint ? "paint," : "tick,") << r.wallUs << "," << r.timerIntervalMs << "," << (int) r.drained << "\n";
        });
        out << "unsaved_audio_records,unsaved_ui_records\n"
            << (juce::int64) trace.audio.dropped.exchange(0) << "," << (juce::int64) trace.gui.dropped.exchange(0) << "\n";
        juce::SystemClipboard::copyTextToClipboard(out.toUTF8());
    }
   #endif

    // AUv3 retains its established host parameter list. Its private state
    // parameters notify the editor, but must not open host automation gestures.
    class SpeedParameter
    {
    public:
        SpeedParameter(juce::RangedAudioParameter& p, std::function<void(float)> update)
            : parameter(p), attachment(p, std::move(update), nullptr), hosted(p.getParameterIndex() >= 0) {}
        void initialise() { attachment.sendInitialUpdate(); }
        void begin() { if (hosted) attachment.beginGesture(); }
        void end() { if (hosted) attachment.endGesture(); }
        void set(float value, bool withinGesture = false)
        {
            if (!hosted)
            {
                const auto normalised = parameter.convertTo0to1(value);
                if (parameter.getValue() != normalised) parameter.setValueNotifyingHost(normalised);
            }
            else if (withinGesture) attachment.setValueAsPartOfGesture(value);
            else attachment.setValueAsCompleteGesture(value);
        }
    private:
        juce::RangedAudioParameter& parameter;
        juce::ParameterAttachment attachment;
        bool hosted;
    };

    // A normal 0..100 slider with a host-side "Shared" sentinel. Only explicit
    // user edits open a gesture. Incoming automation never writes back.
    class SpeedBinding final : private juce::Slider::Listener
    {
    public:
        SpeedBinding(juce::RangedAudioParameter& p, ValueDial& d, ValueDial& main)
            : dial(d), shared(main), binding(p, [this](float v) { stored = v; refresh(); })
        {
            dial.setRange(0.0, 100.0);
            const auto defaultValue = p.convertFrom0to1(p.getDefaultValue());
            dial.setDefaultValue(parameters::directionalSpeed(defaultValue, static_cast<float>(shared.getDoubleClickReturnValue())));
            dial.addListener(this);
            binding.initialise();
        }
        ~SpeedBinding() override { dial.removeListener(this); }
        void refresh()
        {
            dial.setValue(parameters::directionalSpeed(stored, static_cast<float>(shared.getValue())), juce::dontSendNotification);
            shared.repaint();
        }
        void captureShared() { if (stored < 0.0f) binding.set(static_cast<float>(shared.getValue())); }
    private:
        void sliderDragStarted(juce::Slider*) override { dragging = true; binding.begin(); }
        void sliderDragEnded(juce::Slider*) override { dragging = false; binding.end(); }
        void sliderValueChanged(juce::Slider* s) override
        {
            const auto v = static_cast<float>(s->getValue());
            binding.set(v, dragging);
        }
        ValueDial& dial;
        ValueDial& shared;
        float stored = -1.0f;
        bool dragging = false;
        SpeedParameter binding;
    };

    void refreshSpeedMode()
    {
        speed.setSplit(speedSplit);
        refreshDependentControls();
    }

    double getSilenceGainSpan() const
    {
        const auto aim = target.getValue();
        return aim - parameters::effectiveSilence(silence.getValue(), aim);
    }

    void refreshLinkedSilenceDisplay()
    {
        silenceCompress.setDisplayOverride(getSilenceLinkButton().getToggleState()
            ? std::optional<double>{ upward.getValue() } : std::nullopt);
    }

    void showSettings(bool visible)
    {
        legacyOverlay.setVisible(false);
       #if JUCE_WINDOWS || JUCE_MAC
        updateOverlay.setVisible(false);
        manualCheck = false;
       #endif
        root.setEnabled(!visible);
        settings.setVisible(visible);
        if (visible)
        {
           #if JUCE_WINDOWS || JUCE_MAC
            refreshReleaseUpdates();
           #endif
            settings.refreshUserSettings();
            syncGuiPreferences();
            settings.toFront(false);
            settings.focusDone();
        }
        else
            getSettingsButton().grabKeyboardFocus();
    }

    static std::unique_ptr<juce::ParameterAttachment> bindLocalToggle(juce::AudioParameterBool& parameter,
                                                                       juce::Button& button)
    {
        auto attachment = std::make_unique<juce::ParameterAttachment>(parameter, [&button](float value)
        {
            button.setToggleState(value >= 0.5f, juce::dontSendNotification);
        }, nullptr);
        button.onClick = [&parameter, &button] { parameter = button.getToggleState(); };
        attachment->sendInitialUpdate();
        return attachment;
    }

    void attachToggle(juce::AudioProcessorValueTreeState& state, parameters::ToggleId id,
                      juce::Button& button)
    {
        toggleAttachments[static_cast<std::size_t>(id)] =
            std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
                state, parameters::spec(id).id, button);
    }

    static ValueDial::Style dialStyle(DialId id, ValueDial::Shape shape, juce::Colour accent)
    {
        return { shape, accent, parameters::spec(id).units, 1 };
    }

    static ControlGroup::Style verticalStyle() { return {}; }
    enum TitleLeftButtonIndex : std::size_t { powerButtonIndex, deltaButtonIndex };
    enum TitleRightButtonIndex : std::size_t
    {
        legacyButtonIndex, previousPresetButtonIndex, presetButtonIndex,
        nextPresetButtonIndex, helpButtonIndex, settingsButtonIndex
    };

    static TitleGroup::Style titleStyle()
    {
        constexpr float presetArrowScale = 0.8f;
        TitleGroup::Style s;
        s.leftButtons = {
            { text::enableAudio, icons::power(), TitleGroup::ButtonMode::latching, true, colours::neutral },
            { text::delta, icons::ear(), TitleGroup::ButtonMode::latching }
        };
        s.rightButtons = {
            { text::legacyMode, {}, TitleGroup::ButtonMode::latching, true, colours::silence },
            { text::previousPreset, icons::horizontalChevron(false), TitleGroup::ButtonMode::instant, false, colours::neutral, 34, -1, presetArrowScale },
            { text::presets, {}, TitleGroup::ButtonMode::instant, false, colours::neutral, 160, 2 },
            { text::nextPreset, icons::horizontalChevron(true), TitleGroup::ButtonMode::instant, false, colours::neutral, 34, 2, presetArrowScale },
            { text::showTooltips, icons::question(), TitleGroup::ButtonMode::latching },
            { text::settings, icons::gear() }
        };
        return s;
    }
    static ControlGroup::Style horizontalStyle()
    {
        ControlGroup::Style s;
        s.layout = ControlGroup::Layout::horizontal;
        return s;
    }
    static ControlGroup::Style independenceStyle()
    {
        auto s = horizontalStyle();
        s.rightButton = ControlGroup::ButtonStyle { text::generateBandwidth, icons::tonalExpansion(),
            ControlGroup::ButtonMode::latching, true, colours::bandwidth };
        return s;
    }
    static ControlGroup::Style silenceStyle()
    {
        auto s = horizontalStyle();
        s.leftButton = ControlGroup::ButtonStyle { text::enableSilence, icons::power(),
            ControlGroup::ButtonMode::latching, true, colours::silence };
        s.rightButton = ControlGroup::ButtonStyle { text::linkSilence, icons::link(),
            ControlGroup::ButtonMode::latching, true, colours::upward };
        return s;
    }
    static ControlGroup::Style limiterStyle()
    {
        ControlGroup::Style s;
        s.layout = ControlGroup::Layout::horizontal;
        juce::Path circle;
        circle.addEllipse(0.0f, 0.0f, 1.0f, 1.0f);
        s.leftButton = ControlGroup::ButtonStyle { text::learnPregain, circle,
            ControlGroup::ButtonMode::latching, false, juce::Colours::white };
        s.leftButton->iconScale = 0.55f;
        s.leftButton->activeIconColour = juce::Colours::red;
        s.rightButton = ControlGroup::ButtonStyle { text::enableLimiter, icons::power(),
            ControlGroup::ButtonMode::latching, true, colours::limiter };
        return s;
    }

    Fonts fonts;
    EditorLookAndFeel editorLookAndFeel { fonts };
    UiLanguage displayedLanguage = resolvedUiLanguage(UiPreferences::language());
    Layout layout;
    double baseScale = 1.0, effectiveScale = 1.0;
    unsigned preferenceRevision = 0;
    bool simpleRendering = UiPreferences::simpleGui();
    bool deltaMonitoring = false, monoOutput = false;
    juce::Component root;
    juce::Image backgroundShadows;
    // Groups are declared after their non-owning children, so groups die first.
    ValueDial target, speed, downward, upward, silence, pregain, limiterTarget;
    ValueDial silenceCompress, spatialBalance, tonalBalance;
    TitleGroup titleBar;
    ControlGroup algorithm, compress, independence, silenceGroup, limit;
    HistoryView history;
    ImagingView imaging;
    SpectralView spectral;
    PresetBrowser presets;
    std::unique_ptr<TitleGroup> virtualMicBar;
    std::unique_ptr<DropdownMenu> deviceMenu;
    juce::String displayedInput;
    juce::Button* sidechainButton = nullptr;
    SettingsOverlay settings;
    LearningOverlay learningOverlay { fonts };
    PresetLearningTip presetLearningTip { fonts };
    HoverOverlay legacyOverlay { fonts };
   #if JUCE_WINDOWS || JUCE_MAC
    std::shared_ptr<ReleaseUpdates> updates;
    HoverOverlay updateOverlay { fonts, true };
    UpdateConsentDialog updateConsent { fonts };
    const char* updateFormat = nullptr;
    bool manualCheck = false;
   #endif
    std::optional<dsp::DspVersionSelection> displayedDspVersions;
    ControlHelp help;
    // Destroy attachments before the controls they reference.
    bool speedSplit = false;
    std::unique_ptr<SpeedBinding> cutBinding, liftBinding;
    std::unique_ptr<SpeedParameter> splitAttachment;
    std::unique_ptr<juce::ParameterAttachment> localSidechainAttachment;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>,
               parameters::dials.size()> dialAttachments;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>,
               parameters::toggles.size()> toggleAttachments;
};
}
