#pragma once

// Set to 1 in Projucer's project-wide preprocessor definitions for a diagnostic build.
#ifndef LOUDNESS_PROFILE
 #define LOUDNESS_PROFILE 0
#endif

#if LOUDNESS_PROFILE
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>

namespace loudness::dsp::profile
{
using Clock = std::chrono::steady_clock;
inline double microseconds(Clock::time_point start) noexcept
{
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

// Stop writing when full. The reader owns every published slot until it commits
// its snapshot. Copying a trace on the message thread cannot stall the producer.
template <class Record, unsigned capacity>
class Records
{
public:
    void push(const Record& data) noexcept
    {
        const auto w = write.load(std::memory_order_relaxed);
        const auto next = (w + 1) % (capacity + 1);
        if (next == read.load(std::memory_order_acquire))
        {
            dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        records[w] = data;
        write.store(next, std::memory_order_release);
    }

    template <class Sink>
    void drain(Sink&& sink)
    {
        const auto end = write.load(std::memory_order_acquire);
        auto r = read.load(std::memory_order_relaxed);
        while (r != end)
        {
            sink(records[r]);
            r = (r + 1) % (capacity + 1);
        }
        read.store(end, std::memory_order_release);
    }
    std::atomic<unsigned> dropped { 0 };
private:
    std::unique_ptr<Record[]> records { new Record[capacity + 1] };
    std::atomic<unsigned> read { 0 }, write { 0 };
};

struct Callback
{
    double rate = 0, wallUs = 0, hopUs = 0, fftUs = 0, limiterUs = 0;
    unsigned samples = 0, tiles = 0, longWindows = 0, shortWindows = 0;
    unsigned published = 0, droppedHistory = 0;
};
struct Gui
{
    double wallUs = 0, timerIntervalMs = 0;
    unsigned drained = 0;
    bool paint = false;
};
struct Trace
{
    Records<Callback, 32768> audio;
    Records<Gui, 8192> gui;
};

// Points to this instance only for the lifetime of its current callback.
inline thread_local Callback* active = nullptr;
struct CallbackScope
{
    Callback sample;
    Trace& trace;
    Callback* previous = active;
    Clock::time_point start = Clock::now();
    CallbackScope(Trace& t, int n, double rate) : trace(t)
    {
        sample.samples = static_cast<unsigned>(n);
        sample.rate = rate;
        active = &sample;
    }
    ~CallbackScope()
    {
        sample.wallUs = microseconds(start);
        active = previous;
        trace.audio.push(sample);
    }
};
struct Stage
{
    double Callback::* counter;
    Clock::time_point start = Clock::now();
    ~Stage() { if (active) active->*counter += microseconds(start); }
};
struct GuiScope
{
    Trace& trace;
    Gui sample;
    Clock::time_point start = Clock::now();
    ~GuiScope()
    {
        sample.wallUs = microseconds(start);
        trace.gui.push(sample);
    }
};
}
#endif
