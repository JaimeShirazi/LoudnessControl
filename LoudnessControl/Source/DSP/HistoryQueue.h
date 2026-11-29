#pragma once

#include "PerformanceTrace.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace loudness::dsp
{
// A single aligned measurement frame. Levels are finite LUFS values; map
// silence/non-finite meter results to a finite display floor before publishing.
// output is after loudness correction, BEFORE the optional peak limiter.
// time is in seconds on the current audio processing stream's timeline.
struct HistorySample
{
    double time;
    float input, adjusted, output;
    // Actual DSP exclusion state, held until the next measurement frame.
    // False when the silence detector is disabled.
    bool excludedFromWindow = false;
    // Positive dB of peak limiter attenuation since the preceding frame,
    // including this timestamp. Zero for unaffected audio, silence or dry bypass.
    float limiterReductionDb = 0.0f;
    // True if the displayed programme meter window contains actual input.
    // Filter ring-out in digital silence should not set the plot's scale.
    bool programmePresent = true;
    bool followsDrop = false;   // missing measurements before this one
};

// Single producer (audio processing/lifecycle), single consumer (editor timer).
// No allocations or locks in the producer. A full queue drops new frames.
// Never reset queue indices from the producer while the editor is reading.
class HistoryQueue
{
public:
    static constexpr std::uint32_t capacity = 2048;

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
    bool droppedSincePublish = false;  // producer only
    std::array<Frame, storageSize> frames {};
    std::atomic<std::uint32_t> readIndex { 0 }, writeIndex { 0 }, stream { 0 };
};
}
