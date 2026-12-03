#pragma once

#include "../Parameters.h"
#include "ControlGroup.h"
#include "ControlHelp.h"
#include "TitleGroup.h"
#include "HistoryView.h"
#include "LayoutScale.h"
#include "SettingsOverlay.h"
#include "ValueDial.h"
#include <array>
#include <memory>
#include <optional>

namespace loudness::ui
{
class LoudnessEditorView : public juce::Component
{
public:
    using DialId = parameters::DialId;

    // Sizes are logical UI units. Change these to adjust the layout, not the scale formula.
    struct Layout
    {
        int sideWidth = 224;
        int centreMinWidth = 280;
        int padding = 8;
        int gap = 8;
        int largeDialHeight = 226;
        int smallDialHeight = 94;
    };

    explicit LoudnessEditorView(juce::AudioProcessorValueTreeState& state,
                                dsp::HistoryQueue& historyQueue,
                                Fonts fontsToUse = {}, juce::String version = juce::String("v") + JucePlugin_VersionString)
        : LoudnessEditorView(state, historyQueue, std::move(fontsToUse), std::move(version), Layout{}) {}

    LoudnessEditorView(juce::AudioProcessorValueTreeState& state,
                       dsp::HistoryQueue& historyQueue,
                       Fonts fontsToUse, juce::String version, Layout layoutToUse)
        : fonts(std::move(fontsToUse)), layout(layoutToUse),
          target(fonts, "Target", dialStyle(DialId::target, ValueDial::Shape::radial, colours::target)),
          speed(fonts, "Speed", dialStyle(DialId::speed, ValueDial::Shape::radial, colours::neutral)),
          downward(fonts, "Downward", dialStyle(DialId::downward, ValueDial::Shape::radial, colours::downward)),
          upward(fonts, "Upward", dialStyle(DialId::upward, ValueDial::Shape::radial, colours::upward)),
          silence(fonts, "Threshold", dialStyle(DialId::silence, ValueDial::Shape::vertical, colours::silence)),
          pregain(fonts, "Pregain", dialStyle(DialId::pregain, ValueDial::Shape::vertical, colours::pregain)),
          limiterTarget(fonts, "Peak", dialStyle(DialId::limiterTarget, ValueDial::Shape::vertical, colours::limiter)),
          limiterSpeed(fonts, "Speed", dialStyle(DialId::limiterSpeed, ValueDial::Shape::vertical, colours::limiter)),
          silenceCompress(fonts, "Compress", dialStyle(DialId::silenceCompress, ValueDial::Shape::vertical, colours::silence)),
          stereoIndependence(fonts, "Stereo", dialStyle(DialId::stereoIndependence, ValueDial::Shape::vertical, colours::neutral)),
          spectralIndependence(fonts, "Spectral", dialStyle(DialId::spectralIndependence, ValueDial::Shape::vertical, colours::neutral)),
          dryMix(fonts, "Dry Mix", dialStyle(DialId::dryMix, ValueDial::Shape::vertical, colours::neutral)),
          titleBar(fonts, "LOUDNESS Control", std::move(version), titleStyle(), loudness::ui::Fonts::Style::headerBold, loudness::ui::Fonts::Style::headerVersion),
          algorithm(fonts, "Algorithm", verticalStyle()),
          compress(fonts, "Compress", verticalStyle()),
          independence(fonts, "Independence", independenceStyle()),
          utilities(fonts, "I/O", horizontalStyle()),
          silenceGroup(fonts, "Silence", silenceStyle()),
          limit(fonts, "Limit", limiterStyle()),
          history(fonts, state, historyQueue), settings(fonts), help(*this, fonts)
    {
        setOpaque(true);
        addAndMakeVisible(root);
        for (auto* component : std::array<juce::Component*, 8> {
                 &titleBar, &algorithm, &compress, &independence, &utilities, &silenceGroup, &limit, &history })
            root.addAndMakeVisible(*component);
        addChildComponent(settings); // Above the root, initially hidden.
        addChildComponent(help);

        algorithm.addControl(target, layout.largeDialHeight);
        algorithm.addControl(speed, layout.largeDialHeight);
        compress.addControl(downward, layout.largeDialHeight);
        compress.addControl(upward, layout.largeDialHeight);
        independence.addControl(stereoIndependence, layout.smallDialHeight);
        independence.addControl(spectralIndependence, layout.smallDialHeight);
        utilities.addControl(pregain, layout.smallDialHeight);
        utilities.addControl(dryMix, layout.smallDialHeight);
        silenceGroup.addControl(silence, layout.smallDialHeight);
        silenceGroup.addControl(silenceCompress, layout.smallDialHeight);
        limit.addControl(limiterTarget, layout.smallDialHeight);
        limit.addControl(limiterSpeed, layout.smallDialHeight);

        for (std::size_t i = 0; i < parameters::dials.size(); ++i)
        {
            const auto& spec = parameters::dials[i];
            auto& dial = getDial(static_cast<DialId>(i));
            ControlHelp::describe(dial, helpText::dials[i]);
            dial.setRange(spec.minimum, spec.maximum, 0.0);
            // The attachment sets the current value, range and double-click default.
            dialAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                state, spec.id, dial.getSlider());
        }
        attachToggle(state, parameters::ToggleId::silenceEnabled, getSilenceButton());
        attachToggle(state, parameters::ToggleId::silenceCompressLinked, getSilenceLinkButton());
        attachToggle(state, parameters::ToggleId::limiterEnabled, getLimiterButton());
        attachToggle(state, parameters::ToggleId::limiterSpeedLinked, getLimiterLinkButton());

        if (state.getParameter(parameters::spec(parameters::ToggleId::sidechain).id) != nullptr)
            attachToggle(state, parameters::ToggleId::sidechain, *titleBar.getRightButton(sidechainButtonIndex));
        auto& wand = *independence.getRightButton();
        if constexpr (dsp::tuning::enableBandwidthExtension)
        {
            if (state.getParameter(parameters::spec(parameters::ToggleId::bandwidthExtension).id))
                attachToggle(state, parameters::ToggleId::bandwidthExtension, wand);
        }
        else
        {
            wand.setToggleState(false, juce::dontSendNotification);
            wand.setEnabled(false);
        }
        ControlHelp::describe(wand, helpText::generator);
        ControlHelp::describe(getDeltaButton(), helpText::delta);
        ControlHelp::describe(getHelpButton(), helpText::help);
        ControlHelp::describe(*titleBar.getRightButton(sidechainButtonIndex), helpText::sidechain);
        ControlHelp::describe(getSettingsButton(), helpText::settings);
        ControlHelp::describe(getSilenceButton(), helpText::silence);
        ControlHelp::describe(getSilenceLinkButton(), helpText::silenceLink);
        ControlHelp::describe(getLimiterButton(), helpText::limiter);
        ControlHelp::describe(getLimiterLinkButton(), helpText::limiterLink);
        ControlHelp::describe(history, helpText::history);
        getHelpButton().onClick = [this] { help.enableHelp(getHelpButton().getToggleState(), getHelpButton()); };

        // Silence Compress remains a signed percentage internally. Positive
        // values represent a gain in LU relative to the effective threshold.
        silenceCompress.setReadoutMapping(
            [this](double percent) -> ValueDial::Readout
            {
                if (percent < 0.0)
                    return { percent, "%", colours::downward };
                const auto gain = getSilenceGainSpan() * (percent * 0.01);
                return { gain, " LU", gain > 0.0 ? colours::upward : colours::neutral, true };
            },
            [this](double value, const juce::String& unit) -> std::optional<double>
            {
                // Bare negative numbers are percentages; bare nonnegative
                // numbers are LU. An explicit % always selects raw percentage.
                if (unit == "%" || unit.isEmpty())
                    return juce::jlimit(-100.0, 100.0, value);
                if ((!unit.isEmpty() && !unit.equalsIgnoreCase("LU")) || value < 0.0)
                    return std::nullopt;

                const auto span = getSilenceGainSpan();
                if (span <= 0.0)
                    return value == 0.0 ? std::optional<double>{ 0.0 } : std::nullopt;
                // Clamp before dividing to keep even very large entries finite.
                return 100.0 * (juce::jlimit(0.0, span, value) / span);
            },
            "0123456789.-+%LUlu ");

        // Native attachments notify listeners for host playback and state restore too.
        target.onValueChange = [this]
        {
            silence.setUserMaximum(target.getValue());
            silenceCompress.repaint();
        };
        silence.onValueChange = [this] { silenceCompress.repaint(); };
        speed.onValueChange = [this] { refreshLinkedSpeedDisplay(); };
        upward.onValueChange = [this] { refreshLinkedSilenceDisplay(); };

        getSettingsButton().onClick = [this] { showSettings(true); };
        getSilenceButton().onClick = [this] { refreshDependentControls(); };
        getSilenceLinkButton().onClick = [this] { refreshDependentControls(); };
        getLimiterButton().onClick = [this] { refreshDependentControls(); };
        getLimiterLinkButton().onClick = [this] { refreshDependentControls(); };
       #if LOUDNESS_PROFILE
        settings.setTimingExport([&historyQueue] { copyTimings(historyQueue.timings); });
       #endif
        settings.onScaleChanged = [this](double value) { setBaseScale(value); };
        settings.onDismiss = [this] { showSettings(false); };
        refreshDependentControls();
    }

    ~LoudnessEditorView() override
    {
        // End any open gesture while the parameter attachments still exist.
        for (std::size_t i = 0; i < parameters::dials.size(); ++i)
            getDial(static_cast<DialId>(i)).endInteraction();
    }

    void bindEditorOnlySidechain(juce::AudioParameterBool& parameter)
    {
        localSidechainAttachment = bindLocalToggle(parameter, *titleBar.getRightButton(sidechainButtonIndex));
    }

    void bindEditorOnlyBandwidthExtension(juce::AudioParameterBool& parameter)
    {
        if constexpr (dsp::tuning::enableBandwidthExtension)
            localBandwidthAttachment = bindLocalToggle(parameter, *independence.getRightButton());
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
            case DialId::silenceCompress: return silenceCompress;
            case DialId::stereoIndependence: return stereoIndependence;
            case DialId::spectralIndependence: return spectralIndependence;
            case DialId::dryMix: return dryMix;
        }
        jassertfalse;
        return target;
    }

    juce::Button& getSilenceButton()    { return *silenceGroup.getLeftButton(); }
    juce::Button& getSilenceLinkButton(){ return *silenceGroup.getRightButton(); }
    juce::Button& getLimiterButton()    { return *limit.getLeftButton(); }
    juce::Button& getLimiterLinkButton(){ return *limit.getRightButton(); }
    juce::Button& getDeltaButton()      { return *titleBar.getRightButton(deltaButtonIndex); }
    juce::Button& getHelpButton()       { return *titleBar.getRightButton(helpButtonIndex); }
    juce::Button& getSettingsButton()   { return *titleBar.getRightButton(settingsButtonIndex); }
    
    void refreshDependentControls()
    {
        const bool silenceOn = getSilenceButton().getToggleState();
        const bool silenceCompressEditable = silenceOn && !getSilenceLinkButton().getToggleState();
        const bool limiterOn = getLimiterButton().getToggleState();
        const bool linked = getLimiterLinkButton().getToggleState();
        const bool speedEditable = limiterOn && !linked;

        // Never push an effective value into an unrelated automation parameter.
        silence.setUserMaximum(target.getValue());
        refreshLinkedSpeedDisplay();
        silence.setEnabled(silenceOn);
        silence.setAlpha(silenceOn ? 1.0f : 0.45f);
        refreshLinkedSilenceDisplay();
        silenceCompress.setEnabled(silenceCompressEditable);
        silenceCompress.setAlpha(silenceCompressEditable ? 1.0f : 0.45f);
        limiterTarget.setEnabled(limiterOn);
        limiterTarget.setAlpha(limiterOn ? 1.0f : 0.45f);
        limiterSpeed.setEnabled(speedEditable);
        limiterSpeed.setAlpha(speedEditable ? 1.0f : 0.45f);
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
        const int leftHeight = algorithm.getPreferredHeight() + independence.getPreferredHeight()
                             + utilities.getPreferredHeight() + 2 * layout.gap;
        const int rightHeight = compress.getPreferredHeight() + silenceGroup.getPreferredHeight()
                              + limit.getPreferredHeight() + 2 * layout.gap;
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
        independence.setBounds(left.removeFromTop(independence.getPreferredHeight()));
        left.removeFromTop(layout.gap);
        utilities.setBounds(left.removeFromTop(utilities.getPreferredHeight()));
        compress.setBounds(right.removeFromTop(compress.getPreferredHeight()));
        right.removeFromTop(layout.gap);
        silenceGroup.setBounds(right.removeFromTop(silenceGroup.getPreferredHeight()));
        right.removeFromTop(layout.gap);
        limit.setBounds(right.removeFromTop(limit.getPreferredHeight()));
        settings.setBounds(getLocalBounds());
        help.updateLayout(effectiveScale);
    }

private:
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

    void refreshLinkedSpeedDisplay()
    {
        limiterSpeed.setDisplayOverride(getLimiterLinkButton().getToggleState()
            ? std::optional<double>{ speed.getValue() } : std::nullopt);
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
        const juce::String units(parameters::spec(id).units);
        return { shape, accent, units == "%" ? units : juce::String(" ") + units, 1 };
    }

    static ControlGroup::Style verticalStyle() { return {}; }
    static constexpr std::size_t deltaButtonIndex = 0, helpButtonIndex = 1, sidechainButtonIndex = 2, settingsButtonIndex = 3;
    static TitleGroup::Style titleStyle()
    {
        TitleGroup::Style s;
        s.rightButtons = {
            { "Delta", {}, TitleGroup::ButtonMode::latching },
            { "Sidechain", {}, TitleGroup::ButtonMode::latching },
            { "Show tooltips", icons::question(), TitleGroup::ButtonMode::latching },
            { "Settings", icons::gear() }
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
        s.rightButton = ControlGroup::ButtonStyle { "Generate missing bandwidth", icons::wand(),
            ControlGroup::ButtonMode::latching, true, colours::neutral };
        return s;
    }
    static ControlGroup::Style silenceStyle()
    {
        auto s = horizontalStyle();
        s.leftButton = ControlGroup::ButtonStyle { "Enable silence threshold", icons::power(),
            ControlGroup::ButtonMode::latching, true, colours::silence };
        s.rightButton = ControlGroup::ButtonStyle { "Link silence compression to upward compression", icons::link(),
            ControlGroup::ButtonMode::latching, true, colours::upward };
        return s;
    }
    static ControlGroup::Style limiterStyle()
    {
        ControlGroup::Style s;
        s.layout = ControlGroup::Layout::horizontal;
        s.leftButton = ControlGroup::ButtonStyle { "Enable limiter", icons::power(),
            ControlGroup::ButtonMode::latching, true, colours::limiter };
        s.rightButton = ControlGroup::ButtonStyle { "Link limiter speed", icons::link(),
            ControlGroup::ButtonMode::latching, true, colours::neutral };
        return s;
    }

    Fonts fonts;
    Layout layout;
    double baseScale = 1.0, effectiveScale = 1.0;
    juce::Component root;
    // Groups are declared after their non-owning children, so groups die first.
    ValueDial target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed;
    ValueDial silenceCompress, stereoIndependence, spectralIndependence, dryMix;
    TitleGroup titleBar;
    ControlGroup algorithm, compress, independence, utilities, silenceGroup, limit;
    HistoryView history;
    SettingsOverlay settings;
    ControlHelp help;
    // Destroy attachments before the controls they reference.
    std::unique_ptr<juce::ParameterAttachment> localSidechainAttachment, localBandwidthAttachment;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>,
               parameters::dials.size()> dialAttachments;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>,
               parameters::toggles.size()> toggleAttachments;
};
}
