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
class LoudnessControlAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    LoudnessControlAudioProcessorEditor (LoudnessControlAudioProcessor&);
    ~LoudnessControlAudioProcessorEditor() override;

    //==============================================================================
    void resized() override;
   #if JUCE_IOS && defined(LOUDNESS_IOS_SAFE_AREA)
    void paint(juce::Graphics&) override;
   #endif
   #if JUCE_MAC || JUCE_IOS
    void parentHierarchyChanged() override;
   #endif
    loudness::ui::LoudnessEditorView& getView() { return view; }

private:
    void timerCallback() override;
    void refreshLearningControls();
    LoudnessControlAudioProcessor& processor;
    loudness::ui::LoudnessEditorView view;
   #if JUCE_IOS && defined(LOUDNESS_IOS_SAFE_AREA)
    juce::Colour safeAreaBackground;
   #endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessControlAudioProcessorEditor)
};
