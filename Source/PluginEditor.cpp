/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <BinaryData.h>

namespace
{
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
    : AudioProcessorEditor (&p), view (p.parameters, p.getHistoryQueue(), makeFonts())
{
    if (auto* localSidechain = p.getEditorOnlySidechain())
        view.bindEditorOnlySidechain(*localSidechain);
    if (auto* generator = p.getEditorOnlyBandwidthExtension())
        view.bindEditorOnlyBandwidthExtension(*generator);
    view.bindSpeedControls(p.getSpeedParameters(), *p.parameters.getParameter(
        loudness::parameters::spec(loudness::parameters::ToggleId::limiterSpeedLinked).id));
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

void LoudnessControlAudioProcessorEditor::resized()
{
    view.setBounds(getLocalBounds());
}
