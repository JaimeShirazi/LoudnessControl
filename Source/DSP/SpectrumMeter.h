#pragma once

#include "DspSupport.h"
#include "MeterQueue.h"
#include <cstdint>

namespace loudness::dsp
{
struct SpectrumFrame
{
    static constexpr int bands = 10, framesPerSecond = 24;
    enum Stage { input, tonal, output, stageCount };
    using Powers = std::array<float, bands>;

    std::array<Powers, stageCount> power {};
    std::uint32_t stream = 0;
};

using SpectrumQueue = MeterQueue<SpectrumFrame>;

// Octave powers from a multirate half-band tree. Stereo is combined in power
// so opposite-polarity channels remain visible.
class SpectrumMeter
{
public:
    void prepare(double rate, int channelCount) noexcept
    {
        channels = channelCount;
        sampleRate = rate;
        setQueue(nullptr, 0);
    }

    void setQueue(SpectrumQueue* next, std::uint32_t stream) noexcept
    {
        const auto cadence = next != nullptr ? next->getFrameRate() : SpectrumFrame::framesPerSecond;
        if (next == queue && stream == frame.stream && frameRate == cadence) return;
        frameRate = cadence;
        interval = std::max(1, static_cast<int>(std::lround(sampleRate / frameRate)));
        queue = next;
        taps = {};
        frame = {};
        frame.stream = stream;
        position = 0;
    }

    bool isActive() const noexcept { return queue != nullptr; }

    void push(const Stereo& input, const Stereo& tonal, const Stereo& output) noexcept
    {
        collect(taps[SpectrumFrame::input], input);
        collect(taps[SpectrumFrame::tonal], tonal);
        collect(taps[SpectrumFrame::output], output);
        if (++position < interval) return;
        position = 0;
        for (int stage = 0; stage < SpectrumFrame::stageCount; ++stage)
        {
            auto& tap = taps[stage];
            auto& power = frame.power[stage];
            for (int band = 0; band < SpectrumFrame::bands; ++band)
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
        std::array<std::array<HalfBandDecimator, SpectrumFrame::bands-1>, 2> tree {};
        std::array<double, SpectrumFrame::bands> energy {};
        std::array<int, SpectrumFrame::bands> count {};
    };

    void collect(Tap& tap, const Stereo& samples) const noexcept
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            double low = samples[ch];
            for (int band = 0; band < SpectrumFrame::bands; ++band)
            {
                double high = low;
                if (band < SpectrumFrame::bands-1 && !tap.tree[ch][band].push(low, &high)) break;
                tap.energy[band] += high * high;
                if (ch == 0) ++tap.count[band];
            }
        }
    }

    SpectrumQueue* queue = nullptr;
    SpectrumFrame frame;
    std::array<Tap, SpectrumFrame::stageCount> taps {};
    double sampleRate = 48000.0;
    unsigned frameRate = 0;
    int channels = 0, interval = 1, position = 0;
};
}
