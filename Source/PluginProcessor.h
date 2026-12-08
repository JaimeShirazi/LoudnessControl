/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "Parameters.h"
#include "DSP/AudioEngine.h"
#include "Standalone/VirtualMicrophone.h"
#include <atomic>

//==============================================================================
/**
*/

class LoudnessControlAudioProcessor  : public juce::AudioProcessor
{
public:
    //==============================================================================
    LoudnessControlAudioProcessor();
    ~LoudnessControlAudioProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::String capturePreset();
    bool applyPreset(const juce::String& xml);

    // The processor owns automation and state independently of the editor.
    juce::AudioProcessorValueTreeState parameters;
    loudness::parameters::Values getParameterValues() const noexcept;
    void setDeltaMonitoringEnabled(bool enabled) noexcept { deltaMonitoring.store(enabled, std::memory_order_relaxed); }
    bool isDeltaMonitoringEnabled() const noexcept { return deltaMonitoring.load(std::memory_order_relaxed); }
#if JUCE_WINDOWS
    void setMicPublisher(VirtualMicrophone* next)
    {
        const juce::ScopedLock lock(getCallbackLock());
        micPublisher = next;
    }
    void setStandalonePreviewEnabled(bool enabled) noexcept { standalonePreview.store(enabled, std::memory_order_relaxed); }
#endif
    juce::AudioParameterBool* getEditorOnlySidechain() noexcept { return editorOnlySidechain.get(); }
    const auto& getSpeedParameters() const noexcept { return speedParameters; }
    loudness::dsp::HistoryQueue& getHistoryQueue() noexcept { return historyQueue; }
    loudness::dsp::DspVersionSelection getDspVersions() const noexcept { return dspVersions.get(); }
    void selectDspVersion(loudness::dsp::DspVersion version) noexcept { dspVersions.select(version); }

private:
    void restoreState(juce::ValueTree, bool preset);
    void updateTransport(int blockSamples) noexcept;
    void processAudio(juce::AudioBuffer<float>&, bool bypassed);
    bool transportPlaying = false, havePosition = false;
    std::int64_t previousStart = 0;
    int previousLength = 0;
    std::atomic<bool> deltaMonitoring { false };
#if JUCE_WINDOWS
    std::atomic<bool> standalonePreview { false };
    VirtualMicrophone* micPublisher = nullptr;
    juce::SmoothedValue<float> standaloneMonitorGain { 0.0f };
#endif
    loudness::dsp::AudioEngine engine;
    loudness::dsp::DspVersionState dspVersions;
    loudness::dsp::HistoryQueue historyQueue;
    std::unique_ptr<juce::AudioParameterBool> editorOnlySidechain;
    std::array<std::unique_ptr<juce::RangedAudioParameter>, loudness::parameters::speedControls.size()> privateSpeed;
    std::array<juce::RangedAudioParameter*, loudness::parameters::speedControls.size()> speedParameters {};
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout(bool publishOptionalToggles);
    std::array<std::atomic<float>*, loudness::parameters::dials.size()> rawDials {};
    std::array<std::atomic<float>*, loudness::parameters::toggles.size()> rawToggles {};

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessControlAudioProcessor)
};
