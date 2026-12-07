#pragma once

#include "DspSupport.h"
#include <atomic>
#include <cstdint>

namespace loudness::dsp
{
class SpectrumQueue
{
public:
    static constexpr int bands = 10, framesPerSecond = 24;
    static constexpr unsigned capacity = 8;
    enum Stage { input, tonal, output, stageCount };
    using Powers = std::array<float, bands>;
    struct Frame
    {
        std::array<Powers, stageCount> power {};
        std::uint32_t stream = 0;
    };

    void setListening(bool enabled) noexcept { listening.store(enabled, std::memory_order_relaxed); }
    bool isListening() const noexcept { return listening.load(std::memory_order_relaxed); }

    void publish(const Frame& frame) noexcept
    {
        const auto i = write.load(std::memory_order_relaxed);
        const unsigned next = (i+1) % capacity;
        if (next == read.load(std::memory_order_acquire)) return;
        frames[i] = frame;
        write.store(next, std::memory_order_release);
    }

    bool pop(Frame& frame) noexcept
    {
        const auto i = read.load(std::memory_order_relaxed);
        if (i == write.load(std::memory_order_acquire)) return false;
        frame = frames[i];
        read.store((i+1) % capacity, std::memory_order_release);
        return true;
    }

private:
    static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    std::array<Frame, capacity> frames {};
    std::atomic<unsigned> read { 0 }, write { 0 };
    std::atomic<bool> listening { false };
};

// Octave powers from a multirate half-band tree. Stereo is combined in power
// so opposite-polarity channels remain visible.
class SpectrumMeter
{
public:
    void prepare(double rate, int channelCount) noexcept
    {
        channels = channelCount;
        interval = std::max(1, static_cast<int>(std::lround(rate / SpectrumQueue::framesPerSecond)));
        setQueue(nullptr, 0);
    }

    void setQueue(SpectrumQueue* next, std::uint32_t stream) noexcept
    {
        if (next == queue && stream == frame.stream) return;
        queue = next;
        taps = {};
        frame = {};
        frame.stream = stream;
        position = 0;
    }

    bool isActive() const noexcept { return queue != nullptr; }

    void push(const Stereo& input, const Stereo& tonal, const Stereo& output) noexcept
    {
        collect(taps[SpectrumQueue::input], input);
        collect(taps[SpectrumQueue::tonal], tonal);
        collect(taps[SpectrumQueue::output], output);
        if (++position < interval) return;
        position = 0;
        for (int stage = 0; stage < SpectrumQueue::stageCount; ++stage)
        {
            auto& tap = taps[stage];
            auto& power = frame.power[stage];
            for (int band = 0; band < SpectrumQueue::bands; ++band)
            {
                const auto mean = static_cast<float>(std::min(4.0, tap.energy[band] /
                    std::max(1, tap.count[band] * channels)));
                power[band] += (mean > power[band] ? 0.66f : 0.37f) * (mean - power[band]);
            }
            tap.energy = {};
            tap.count = {};
        }
        queue->publish(frame);
    }

private:
    struct Tap
    {
        std::array<std::array<HalfBandDecimator, SpectrumQueue::bands-1>, 2> tree {};
        std::array<double, SpectrumQueue::bands> energy {};
        std::array<int, SpectrumQueue::bands> count {};
    };

    void collect(Tap& tap, const Stereo& samples) const noexcept
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            double low = samples[ch];
            for (int band = 0; band < SpectrumQueue::bands; ++band)
            {
                double high = low;
                if (band < SpectrumQueue::bands-1 && !tap.tree[ch][band].push(low, &high)) break;
                tap.energy[band] += high * high;
                if (ch == 0) ++tap.count[band];
            }
        }
    }

    SpectrumQueue* queue = nullptr;
    SpectrumQueue::Frame frame;
    std::array<Tap, SpectrumQueue::stageCount> taps {};
    int channels = 0, interval = 1, position = 0;
};
}
