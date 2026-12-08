#pragma once

#include <array>
#include <atomic>

namespace loudness::dsp
{
// Single audio producer and editor consumer. The producer drops frames on
// overflow, so an offline render never waits for the GUI.
template <typename MeterFrame>
class MeterQueue
{
public:
    using Frame = MeterFrame;
    static constexpr unsigned capacity = 8;

    void setListening(bool enabled) noexcept { listening.store(enabled, std::memory_order_relaxed); }
    bool isListening() const noexcept { return listening.load(std::memory_order_relaxed); }
    void setFrameRate(unsigned rate) noexcept { frameRate.store(rate, std::memory_order_relaxed); }
    unsigned getFrameRate() const noexcept { return frameRate.load(std::memory_order_relaxed); }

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
    std::atomic<unsigned> frameRate { MeterFrame::framesPerSecond };
};

}
