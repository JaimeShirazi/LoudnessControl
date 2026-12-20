/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <BinaryData.h>
#if JUCE_MAC || JUCE_IOS
 #include <os/log.h>
#endif

#if JUCE_IOS && defined(LOUDNESS_IOS_SAFE_AREA)
namespace loudness::ui
{
juce::Rectangle<int> getIosSafeEditorBounds(const juce::Component&);
}
#endif

// Keep both native language names available until the last editor closes.
loudness::ui::Fonts::LanguageFaces::LanguageFaces()
    : japanese(juce::Typeface::createSystemTypefaceFor(BinaryData::MPLUS1Medium_ttf,
                                                       BinaryData::MPLUS1Medium_ttfSize)),
      simplifiedChinese(juce::Typeface::createSystemTypefaceFor(BinaryData::NotoSansSCMedium_ttf,
                                                                BinaryData::NotoSansSCMedium_ttfSize))
{
}

namespace
{
#if JUCE_MAC || JUCE_IOS
const char* audioUnitFormat(juce::AudioProcessor::WrapperType type)
{
    if (type == juce::AudioProcessor::wrapperType_AudioUnit) return "AUv2";
    if (type == juce::AudioProcessor::wrapperType_AudioUnitv3) return "AUv3";
    return nullptr;
}

os_log_t audioUnitEditorLog()
{
    static auto log = os_log_create("com.JaimeShirazi.LoudnessControl", "AudioUnitEditor");
    return log;
}
#endif

loudness::ui::Fonts makeFonts([[maybe_unused]] juce::AudioProcessor::WrapperType type)
{
   #if JUCE_MAC || JUCE_IOS
    if (const auto* format = audioUnitFormat(type))
        os_log(audioUnitEditorLog(), "%{public}s editor creation started", format);
   #endif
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
    : AudioProcessorEditor (&p), processor(p), view (p.parameters, p.getHistoryQueue(), makeFonts(p.wrapperType))
{
    if (auto* localSidechain = p.getEditorOnlySidechain())
        view.bindEditorOnlySidechain(*localSidechain);
    view.bindSpeedControls(p.getSpeedParameters());
    view.bindLearningTarget([&p](double delta) { p.offsetLearningTarget(static_cast<float>(delta)); });
    view.bindPresets([&p] { return p.capturePreset(); }, [this](const juce::String& state)
    {
        const bool applied = processor.applyPreset(state);
        if (applied) refreshLearningControls();
        return applied;
    });
    view.bindSilenceSuggestion([this]
    {
        processor.acceptSilenceSuggestion();
        refreshLearningControls();
    }, [this]
    {
        processor.dismissSilenceSuggestion();
        refreshLearningControls();
    });
    view.bindDspVersion([this](loudness::dsp::DspVersion version)
    {
        processor.selectDspVersion(version);
        timerCallback();
    });
    timerCallback();
    startTimerHz(12);
    auto& delta = view.getDeltaButton();
    delta.onClick = [this, &p]
    {
        const bool enabled = view.getDeltaButton().getToggleState();
        p.setDeltaMonitoringEnabled(enabled);
        view.setDeltaMonitoring(enabled);
    };
    auto& learn = view.getPregainLearningButton();
    learn.onClick = [this]
    {
        processor.setPregainLearningEnabled(view.getPregainLearningButton().getToggleState());
        refreshLearningControls();
    };
    addAndMakeVisible(view);
    setResizable(true, true);
    const auto minimumSize = view.getMinimumLogicalSize();
    const auto minimumWidth = static_cast<int>(std::ceil(minimumSize.x * loudness::ui::SettingsOverlay::minimumScale));
    setResizeLimits(minimumWidth, 260, 4096, 4096);

    // Fit the 3:2 opening size without changing the host's resize limits.
    const auto preferredHeight = static_cast<int>(std::ceil(minimumSize.y * view.getBaseScale()));
    auto aspectUnits = preferredHeight / 2;
    const auto& desktop = juce::Desktop::getInstance();
    if (const auto* display = desktop.getDisplays().getDisplayForPoint(juce::Desktop::getMousePosition().toFloat()))
    {
        const auto screen = display->logicalBounds;
        const auto available = screen.reduced(screen.getWidth() * 0.1f, screen.getHeight() * 0.1f)
                                     .getIntersection(display->userBounds);
        if (!available.isEmpty())
            aspectUnits = juce::jmin(aspectUnits, static_cast<int>(available.getWidth() / 3.0f),
                                                 static_cast<int>(available.getHeight() / 2.0f));
    }

    setSize(aspectUnits * 3, aspectUnits * 2);
   #if JUCE_WINDOWS || JUCE_MAC
    view.bindReleaseUpdates(p.wrapperType);
   #endif
   #if JUCE_MAC || JUCE_IOS
    if (const auto* format = audioUnitFormat(p.wrapperType))
        os_log(audioUnitEditorLog(), "%{public}s editor ready, %d x %d", format, getWidth(), getHeight());
   #endif
}

LoudnessControlAudioProcessorEditor::~LoudnessControlAudioProcessorEditor()
{
    stopTimer();
}

void LoudnessControlAudioProcessorEditor::resized()
{
   #if JUCE_IOS && defined(LOUDNESS_IOS_SAFE_AREA)
    const auto safeBounds = loudness::ui::getIosSafeEditorBounds(*this);
    view.setBounds(safeBounds);
    if (resizableCorner != nullptr)
        resizableCorner->setTopLeftPosition(safeBounds.getRight() - resizableCorner->getWidth(),
                                            safeBounds.getBottom() - resizableCorner->getHeight());
   #else
    view.setBounds(getLocalBounds());
   #endif
}

#if JUCE_IOS && defined(LOUDNESS_IOS_SAFE_AREA)
void LoudnessControlAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(loudness::ui::colours::display(loudness::ui::colours::background));
}
#endif

#if JUCE_MAC || JUCE_IOS
void LoudnessControlAudioProcessorEditor::parentHierarchyChanged()
{
    if (const auto* format = audioUnitFormat(processor.wrapperType); format != nullptr && getPeer() != nullptr)
        os_log(audioUnitEditorLog(), "%{public}s editor attached to a native view, %d x %d", format, getWidth(), getHeight());
}
#endif

void LoudnessControlAudioProcessorEditor::refreshLearningControls()
{
    view.setPregainLearning(processor.isPregainLearningEnabled(), processor.getPregainLearningPreview(),
                            processor.getSilenceSuggestion());
}

void LoudnessControlAudioProcessorEditor::timerCallback()
{
    view.setMonoOutput(processor.hasMonoOutput());
    view.setDeltaMonitoring(processor.isDeltaMonitoringEnabled());
    refreshLearningControls();
    view.setDspVersions(processor.getDspVersions());
    view.syncGuiPreferences();
   #if JUCE_IOS && defined(LOUDNESS_IOS_SAFE_AREA)
    // The host can change its safe area without resizing the editor.
    resized();
    const auto background = loudness::ui::colours::display(loudness::ui::colours::background);
    if (background != safeAreaBackground)
    {
        safeAreaBackground = background;
        repaint();
    }
   #endif
   #if JUCE_WINDOWS || JUCE_MAC
    view.refreshReleaseUpdates();
   #endif
}
