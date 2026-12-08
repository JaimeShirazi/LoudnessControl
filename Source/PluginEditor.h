/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/LoudnessEditorView.h"
#include <optional>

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
    loudness::ui::LoudnessEditorView& getView() { return view; }

private:
    void timerCallback() override;
#if JUCE_WINDOWS
    void setStandalonePreview(bool enabled);
    void setVirtualMic(bool enabled);
    void reportMicFailure(const juce::String&);
    void updateInputMute();
    std::unique_ptr<VirtualMicrophone> virtualMic;
    bool micReady = false, previewEnabled = false;
    std::optional<bool> standaloneMuteBeforePreview;
#endif
    LoudnessControlAudioProcessor& processor;
    loudness::ui::LoudnessEditorView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessControlAudioProcessorEditor)
};
