#pragma once

#include "DspSupport.h"
#include "MeterQueue.h"
#include <cstdint>

namespace loudness::dsp
{
struct ImagingFrame
{
    // Short slices keep alternating panned sounds from averaging into a
    // single apparent position. Profile estimation lives on the GUI thread.
    static constexpr int slices = 4, framesPerSecond = 24;
    struct Energy
    {
        double left = 0.0, right = 0.0, cross = 0.0;
        bool operator==(const Energy& other) const noexcept
        {
            return left == other.left && right == other.right && cross == other.cross;
        }
    };
    std::array<Energy, slices> before {}, after {};
    std::uint32_t stream = 0;
};

using ImagingQueue = MeterQueue<ImagingFrame>;

class ImagingMeter
{
public:
    void prepare(double rate, bool isStereo) noexcept
    {
        stereo = isStereo;
        sampleRate = rate;
        setQueue(nullptr, 0);
    }

    void setQueue(ImagingQueue* next, std::uint32_t stream) noexcept
    {
        const auto cadence = next != nullptr ? next->getFrameRate() : ImagingFrame::framesPerSecond;
        if (next == queue && frame.stream == stream && frameRate == cadence) return;
        frameRate = cadence;
        samplesPerSlice = std::max(1, static_cast<int>(std::lround(
            sampleRate / (frameRate * ImagingFrame::slices))));
        inverseCount = 1.0 / samplesPerSlice;
        queue = next;
        frame = {};
        frame.stream = stream;
        position = slice = 0;
    }

    void push(const Stereo& input, const Stereo& output) noexcept
    {
        if (queue == nullptr) return;
        accumulate(frame.before[slice], input);
        accumulate(frame.after[slice], output);
        if (++position < samplesPerSlice) return;
        position = 0;
        average(frame.before[slice]);
        average(frame.after[slice]);
        if (++slice < ImagingFrame::slices) return;
        queue->publish(frame);
        slice = 0;
        frame.before = {};
        frame.after = {};
    }

private:
    void accumulate(ImagingFrame::Energy& energy, const Stereo& audio) const noexcept
    {
        const double l = audio[0], r = stereo ? audio[1] : l;
        energy.left += l*l;
        energy.right += r*r;
        energy.cross += l*r;
    }

    void average(ImagingFrame::Energy& energy) const noexcept
    {
        energy.left *= inverseCount;
        energy.right *= inverseCount;
        energy.cross *= inverseCount;
    }

    ImagingQueue* queue = nullptr;
    ImagingFrame frame;
    double sampleRate = 48000.0, inverseCount = 1.0;
    unsigned frameRate = 0;
    int samplesPerSlice = 1, position = 0, slice = 0;
    bool stereo = false;
};
}
