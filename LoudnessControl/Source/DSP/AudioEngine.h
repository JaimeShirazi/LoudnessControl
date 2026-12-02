#pragma once

#include "LoudnessLeveller.h"
#include "PeakLimiter.h"

namespace loudness::dsp
{
class AudioEngine
{
public:
    void prepare(double newSampleRate, int newMaximumBlockSize, int newNumChannels);
    void reset() noexcept;
    void playbackStarted() noexcept { leveller.playbackStarted(); }
    // Previously queued audio continues through the delay after a transport edit.
    // Its meters belong to the preceding stream.
    void discardHistoryBeforeNow() noexcept
    {
        firstHistoryClock = clock + static_cast<unsigned>(getLatencySamples());
        intervalGain = 1.0;
    }
    void setTransportStopped(bool stopped) noexcept { transportStopped = stopped; }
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
                 const float* const* sidechain = nullptr, int sidechainChannels = 0) noexcept;

    int getLatencySamples() const noexcept { return static_cast<int>(dryDelay.size()); }

private:
    struct TimedFrame { std::uint64_t due; HistorySample frame; };
    std::vector<TimedFrame> pending;
    std::size_t frameRead = 0, frameWrite = 0;
    std::uint64_t clock = 0, firstHistoryClock = 0;
    double intervalGain = 1.0;
    LoudnessLeveller leveller;
    PeakLimiter limiter;
    std::vector<Stereo> dryDelay;
    Ramp bypass, dryMix, deltaMix;
    int delayPos = 0, channels = 0, fadeSamples = 1;
    std::array<double, 2> recentPeak {}, emergencyGain {1.0, 1.0};
    double emergencyDecay = 0.0, reserve = 1.0;
    bool firstBlock = true, transportStopped = false;
};
}
