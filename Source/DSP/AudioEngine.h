#pragma once

#include "LoudnessLeveller.h"
#include "DspVersion.h"
#include "PeakLimiter.h"
#include "OutputHistoryMeter.h"
#include "PregainLearner.h"
#include <optional>

namespace loudness::dsp
{
class AudioEngine
{
public:
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    void setSpectralDiagnostics(SpectralBalance::Diagnostics d) noexcept { leveller.setSpectralDiagnostics(d); }
#endif
    void prepare(double newSampleRate, int newMaximumBlockSize, int newNumChannels);
    void reset() noexcept;
    void playbackStarted() noexcept { leveller.playbackStarted(); learner.breakSilenceSequence(); }
    // Previously queued audio continues through the delay after a transport edit.
    // Its meters belong to the preceding stream.
    void discardHistoryBeforeNow() noexcept
    {
        firstHistoryClock = clock + static_cast<unsigned>(getLatencySamples());
        outputMeter.reset();
    }
    void releaseResources() noexcept;

    // JUCE's AudioBuffer and the planar entry point share the same sample clock.
    template <typename AudioBuffer>
    void process(AudioBuffer& audio, const parameters::Values& p, HistoryQueue& history,
                 bool bypassed = false) noexcept
    {
        process(audio.getArrayOfWritePointers(), audio.getNumChannels(), audio.getNumSamples(),
                p, history, bypassed);
    }

    void process(float* const* audio, int channelCount, int samples, const parameters::Values&,
                 HistoryQueue&, bool bypassed = false,
                 const float* const* sidechain = nullptr, int sidechainChannels = 0,
                 DspVersion version = latestDspVersion, std::uint16_t learningSession = 0,
                 std::optional<float> targetOffset = {}) noexcept;

    int getLatencySamples() const noexcept { return static_cast<int>(dryDelay.size()); }
    const PregainLearner& getPregainLearner() const noexcept { return learner; }

private:
    // Versioned DSP starts at this block boundary. A new version can select
    // different stages here while keeping the old path and its latency intact.
    template <DspVersion version>
    void processVersion(float* const*, int samples, const parameters::Values&, HistoryQueue&,
                        bool bypassed, const float* const* sidechain, int sidechainChannels,
                        std::uint16_t learningSession, std::optional<float> targetOffset) noexcept;

    DspVersion activeVersion = latestDspVersion;
    OutputHistoryMeter outputMeter;
    std::uint64_t clock = 0, firstHistoryClock = 0;
    LoudnessLeveller leveller;
    PregainLearner learner;
    PeakLimiter limiter;
    std::vector<Stereo> dryDelay;
    Ramp bypass, wetMix, limiterMix, deltaMix;
    int delayPos = 0, channels = 0, fadeSamples = 1;
    std::array<double, 2> recentPeak {}, emergencyGain {1.0, 1.0};
    double emergencyDecay = 0.0, reserve = 1.0;
    bool firstBlock = true;
};
}
