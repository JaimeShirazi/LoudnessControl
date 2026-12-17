/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "Parameters.h"
#include "DSP/AudioEngine.h"
#include <atomic>
#include <cstdint>
#include <limits>
#include <optional>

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
    bool hasMonoOutput() const noexcept { return monoOutput.load(std::memory_order_relaxed); }
    void setPregainLearningEnabled(bool enabled);
    void offsetLearningTarget(float delta) noexcept;
    bool isPregainLearningEnabled() const noexcept { return pregainLearning.load().enabled; }
    std::optional<double> getPregainLearningPreview() const noexcept;
    std::optional<float> getSilenceSuggestion() const noexcept;
    void acceptSilenceSuggestion();
    void dismissSilenceSuggestion() noexcept { silenceSuggestion.store(noSuggestion); }
    juce::AudioParameterBool* getEditorOnlySidechain() noexcept { return editorOnlySidechain.get(); }
    const auto& getSpeedParameters() const noexcept { return speedParameters; }
    loudness::dsp::HistoryQueue& getHistoryQueue() noexcept { return historyQueue; }
    loudness::dsp::DspVersionSelection getDspVersions() const noexcept { return dspVersions.get(); }
    void selectDspVersion(loudness::dsp::DspVersion version) noexcept { dspVersions.select(version); }

private:
    // Publish progress and its session together so old audio cannot update a new take.
    static constexpr auto unmeasured = std::numeric_limits<std::int16_t>::min();
    static constexpr auto noSuggestion = std::numeric_limits<float>::quiet_NaN();
    struct PregainLearningState
    {
        std::uint16_t session = 0;
        bool enabled = false;
        std::int8_t silence = loudness::dsp::SilenceLearner::noThreshold;
        std::int16_t anchor = unmeasured, preview = unmeasured; // Hundredths of a LU or dB.
    };
    static_assert(sizeof(PregainLearningState) == 8 && std::atomic<PregainLearningState>::is_always_lock_free);
    std::atomic<PregainLearningState> pregainLearning { PregainLearningState {} };
    struct LearningTargetOffset
    {
        float db = 0.0f;
        std::uint16_t session = 0, reserved = 0;
    };
    static_assert(std::atomic<LearningTargetOffset>::is_always_lock_free);
    std::atomic<LearningTargetOffset> learningTargetOffset { LearningTargetOffset {} };
    std::atomic<float> silenceSuggestion { noSuggestion };

    void restoreState(juce::ValueTree, bool preset);
    void numChannelsChanged() override;
    void updateTransport(int blockSamples) noexcept;
    void processAudio(juce::AudioBuffer<float>&, bool bypassed);
    bool transportPlaying = false, havePosition = false;
    std::int64_t previousStart = 0;
    int previousLength = 0;
    std::atomic<bool> deltaMonitoring { false };
    std::atomic<bool> monoOutput { getMainBusNumOutputChannels() == 1 };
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
