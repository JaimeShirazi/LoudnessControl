#pragma once

#include "PerformanceTrace.h"
#include "SpectrumMeter.h"
#include "ImagingMeter.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace loudness::dsp
{
// All K-weighted taps share one trailing window on the output clock.
// Output includes limiting, dry mix, host bypass. Delta audition is downstream.
struct HistorySample
{
    double time = 0.0;
    float beforeCompression = 0.0f, afterCompression = 0.0f, output = 0.0f;
    float limiterReductionDb = 0.0f; // Maximum attenuation since the previous frame.
    float silenceMix = 0.0f, pregainMix = 0.0f;
    bool programmePresent = false, followsDrop = false;
    float afterRegularCompression = 0.0f; // Same mix and window, excluding silence processing.
    bool deltaMonitoring = false; // Delta was audible in the interval ending at this sample.
    float beforeTonal = 0.0f, afterTonal = 0.0f;
};

enum class Playback : std::uint32_t { unknown, playing, stopped };

// Single producer (audio processing/lifecycle), single consumer (editor timer).
// No allocations or locks in the producer. A full queue drops new frames.
// Never reset queue indices from the producer while the editor is reading.
class HistoryQueue
{
public:
    static constexpr std::uint32_t capacity = 2048;

    explicit HistoryQueue(bool collectHistory = true) noexcept : historyEnabled(collectHistory) {}
    bool isHistoryEnabled() const noexcept { return historyEnabled; }

   #if LOUDNESS_PROFILE
    profile::Trace timings;
   #endif

    struct Frame
    {
        HistorySample sample;
        std::uint32_t stream;
    };

    // Call only from the producer/lifecycle, not concurrently with publish().
    void beginStream() noexcept
    {
        droppedSincePublish = false;
        stream.fetch_add(1, std::memory_order_release);
    }

    std::uint32_t currentStream() const noexcept
    {
        return stream.load(std::memory_order_acquire);
    }

    void setPlayback(Playback value) noexcept { transport.store(value, std::memory_order_release); }
    Playback playback() const noexcept { return transport.load(std::memory_order_acquire); }
    void setSampleRate(unsigned rate) noexcept { sampleRate.store(rate, std::memory_order_relaxed); }
    unsigned getSampleRate() const noexcept { return sampleRate.load(std::memory_order_relaxed); }
    SpectrumQueue& spectrum() noexcept { return spectrumFrames; }
    ImagingQueue& imaging() noexcept { return imagingFrames; }

    // A false return means the visualization dropped a frame, not an audio error.
    bool publish(HistorySample sample) noexcept
    {
        const auto write = writeIndex.load(std::memory_order_relaxed);
        const auto next = (write + 1) % storageSize;
        if (next == readIndex.load(std::memory_order_acquire))
        {
           #if LOUDNESS_PROFILE
            if (profile::active) ++profile::active->droppedHistory;
           #endif
            droppedSincePublish = true;
            return false;
        }
       #if LOUDNESS_PROFILE
        if (profile::active) ++profile::active->published;
       #endif
        sample.followsDrop = droppedSincePublish;
        droppedSincePublish = false;
        frames[write] = { sample, stream.load(std::memory_order_relaxed) };
        writeIndex.store(next, std::memory_order_release);
        return true;
    }

    bool tryPop(Frame& frame) noexcept
    {
        const auto read = readIndex.load(std::memory_order_relaxed);
        if (read == writeIndex.load(std::memory_order_acquire)) return false;
        frame = frames[read];
        readIndex.store((read + 1) % storageSize, std::memory_order_release);
        return true;
    }

    // Consumer only: start an editor with fresh frames rather than stale backlog.
    void discardPending() noexcept
    {
        readIndex.store(writeIndex.load(std::memory_order_acquire), std::memory_order_release);
    }

private:
    static constexpr std::uint32_t storageSize = capacity + 1;
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
                  "History transport requires lock-free 32-bit atomics");
    const bool historyEnabled;
    std::atomic<Playback> transport { Playback::unknown };
    std::atomic<unsigned> sampleRate { 48000 };
    SpectrumQueue spectrumFrames;
    ImagingQueue imagingFrames;
    bool droppedSincePublish = false;  // producer only
    std::array<Frame, storageSize> frames {};
    std::atomic<std::uint32_t> readIndex { 0 }, writeIndex { 0 }, stream { 0 };
};
}
