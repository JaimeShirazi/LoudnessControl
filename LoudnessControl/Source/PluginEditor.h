/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/LoudnessEditorView.h"

//==============================================================================
/**
*/
class LoudnessControlAudioProcessorEditor  : public juce::AudioProcessorEditor
{
public:
    LoudnessControlAudioProcessorEditor (LoudnessControlAudioProcessor&);

    //==============================================================================
    void resized() override;
    loudness::ui::LoudnessEditorView& getView() { return view; }

private:
    loudness::ui::LoudnessEditorView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessControlAudioProcessorEditor)
};
