/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <BinaryData.h>
#if JUCE_WINDOWS
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace
{
#if JUCE_WINDOWS
juce::StandalonePluginHolder* standaloneHolder(LoudnessControlAudioProcessor& processor)
{
    if (processor.wrapperType != juce::AudioProcessor::wrapperType_Standalone
        || !juce::JUCEApplicationBase::isStandaloneApp()) return nullptr;
    if (auto* holder = juce::StandalonePluginHolder::getInstance();
        holder != nullptr && holder->processor.get() == &processor)
        return holder;
    return nullptr;
}

juce::AudioDeviceManager* standaloneDevices(LoudnessControlAudioProcessor& processor)
{
    if (auto* holder = standaloneHolder(processor)) return &holder->deviceManager;
    return nullptr;
}
#endif

loudness::ui::Fonts makeFonts()
{
    loudness::ui::Fonts fonts;

    fonts.headerBold =
        juce::Typeface::createSystemTypefaceFor(
            BinaryData::SyncopateBold_ttf,
            BinaryData::SyncopateBold_ttfSize
        );

    fonts.headerRegular =
        juce::Typeface::createSystemTypefaceFor(
            BinaryData::SyncopateRegular_ttf,
            BinaryData::SyncopateRegular_ttfSize
        );

    fonts.headerVersion =
        juce::Typeface::createSystemTypefaceFor(
            BinaryData::MajorMonoDisplayRegular_ttf,
            BinaryData::MajorMonoDisplayRegular_ttfSize
        );
        
    fonts.regular =
        juce::Typeface::createSystemTypefaceFor(
            BinaryData::BaumansRegular_ttf,
            BinaryData::BaumansRegular_ttfSize
        );
    return fonts;
}
}

//==============================================================================
LoudnessControlAudioProcessorEditor::LoudnessControlAudioProcessorEditor (LoudnessControlAudioProcessor& p)
    : AudioProcessorEditor (&p), processor(p), view (p.parameters, p.getHistoryQueue(), makeFonts())
{
    if (auto* localSidechain = p.getEditorOnlySidechain())
        view.bindEditorOnlySidechain(*localSidechain);
    view.bindSpeedControls(p.getSpeedParameters());
    view.bindPresets([&p] { return p.capturePreset(); }, [&p](const juce::String& state)
    {
        return p.applyPreset(state);
    });
#if JUCE_WINDOWS
    // The standalone constructor can create the editor before opening audio.
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && juce::JUCEApplicationBase::isStandaloneApp())
        view.enableVirtualMicBar([this]
        {
            using namespace loudness::ui;
            std::vector<DropdownMenu::Row> rows;
            if (auto* devices = standaloneDevices(processor))
                if (auto* type = devices->getCurrentDeviceTypeObject())
                {
                    type->scanForDevices();
                    const auto current = devices->getAudioDeviceSetup().inputDeviceName;
                    for (const auto& name : type->getDeviceNames(true))
                        rows.push_back({ name, 0, name == current, [this, name]
                        {
                            if (auto* manager = standaloneDevices(processor))
                            {
                                auto setup = manager->getAudioDeviceSetup();
                                if (setup.inputDeviceName != name)
                                {
                                    setup.inputDeviceName = name;
                                    setup.useDefaultInputChannels = true;
                                    const auto error = manager->setAudioDeviceSetup(setup, true);
                                    if (error.isNotEmpty())
                                        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                              tr(text::inputDevice), error);
                                }
                            }
                            view.closeDeviceMenu();
                            timerCallback();
                        }, {} });
                }
            if (rows.empty()) rows.push_back({ tr(text::noInputDevices), 0, false, {}, {} });
            return rows;
        }, [this](bool enabled) { setStandalonePreview(enabled); });
#endif
    view.bindDspVersion([this](loudness::dsp::DspVersion version)
    {
        processor.selectDspVersion(version);
        timerCallback();
    });
    timerCallback();
    startTimerHz(12);
    auto& delta = view.getDeltaButton();
    delta.setToggleState(p.isDeltaMonitoringEnabled(), juce::dontSendNotification);
    delta.onClick = [this, &p] { p.setDeltaMonitoringEnabled(view.getDeltaButton().getToggleState()); };
    addAndMakeVisible(view);
    setResizable(true, true);
    setResizeLimits(320, 260, 4096, 4096);
    const auto minimumSize = view.getMinimumLogicalSize();
    const auto scale = view.getBaseScale();

    setSize(1200, static_cast<int>(std::ceil(minimumSize.y * scale)));
}

LoudnessControlAudioProcessorEditor::~LoudnessControlAudioProcessorEditor()
{
    stopTimer();
#if JUCE_WINDOWS
    if (standaloneMuteBeforePreview.has_value()) setStandalonePreview(false);
#endif
}

#if JUCE_WINDOWS
void LoudnessControlAudioProcessorEditor::setStandalonePreview(bool enabled)
{
    if (!enabled) processor.setStandalonePreviewEnabled(false);
    if (auto* holder = standaloneHolder(processor))
    {
        auto& inputMute = holder->getMuteInputValue();
        if (enabled)
        {
            if (!standaloneMuteBeforePreview.has_value()) standaloneMuteBeforePreview = static_cast<bool>(inputMute.getValue());
            inputMute = false;
            processor.setStandalonePreviewEnabled(true);
        }
        else if (standaloneMuteBeforePreview.has_value())
        {
            inputMute = *standaloneMuteBeforePreview;
        }
    }
    if (!enabled) standaloneMuteBeforePreview.reset();
}
#endif

void LoudnessControlAudioProcessorEditor::resized()
{
    view.setBounds(getLocalBounds());
}

void LoudnessControlAudioProcessorEditor::timerCallback()
{
    view.setDspVersions(processor.getDspVersions());
    view.syncGuiPreferences();
#if JUCE_WINDOWS
    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        juce::String name;
        double latency = -1.0;
        if (auto* devices = standaloneDevices(processor))
        {
            name = devices->getAudioDeviceSetup().inputDeviceName;
            if (auto* device = devices->getCurrentAudioDevice(); device != nullptr && !name.isEmpty())
                if (const auto rate = device->getCurrentSampleRate(); rate > 0.0 && !device->getActiveInputChannels().isZero())
                {
                    // A callback period stands in for virtual capture queuing
                    // until a real virtual endpoint can report its latency.
                    const auto frames = juce::jmax(0, device->getInputLatencyInSamples())
                        + processor.getLatencySamples() + device->getCurrentBufferSizeSamples();
                    latency = 1000.0 * frames / rate;
                }
        }
        const auto* peer = getPeer();
        view.updateVirtualMicBar(name, latency, peer != nullptr && peer->isFocused());
    }
#endif
}
