#pragma once

#include <JuceHeader.h>
#include "../Parameters.h"
#include "HistoryQueue.h"
#include <cstdint>

namespace loudness::dsp
{
// Owns the audio algorithm and its persistent processing state. No editor,
// host parameter objects, or UI callbacks belong here.
class AudioEngine
{
public:
    void prepare(double newSampleRate, int newMaximumBlockSize, int newNumChannels);
    void reset() noexcept;
    void releaseResources() noexcept;

    // In-place mono/stereo input -> output. Parameters are in physical units,
    // with silence and limiter linking already resolved by the processor.
    // Do not allocate, lock, or call GUI/host notification APIs here.
    void process(juce::AudioBuffer<float>& audio, const parameters::Values& params,
                 HistoryQueue& history) noexcept;

    // Report the actual fixed algorithmic delay after prepare().
    int getLatencySamples() const noexcept { return 0; }

private:
    double sampleRate = 0.0;
    int maximumBlockSize = 0, numChannels = 0;
    std::uint64_t processedSamples = 0;
};
}
