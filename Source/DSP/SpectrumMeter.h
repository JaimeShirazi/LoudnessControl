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
    Powers musicReferenceDb {};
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
        prepareReference();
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
        frame.musicReferenceDb = musicReferenceDb;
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
                const auto mean = tap.energy[band] / std::max(1, tap.count[band] * channels);
                // Identical averaging for all taps keeps their power ratios
                // meaningful even when the stages move in opposite directions.
                power[band] = finiteFloat(0.40 * power[band] + 0.60 * mean);
            }
            tap.energy = {};
            tap.count = {};
        }
        queue->publish(frame);
    }

private:
    void prepareReference() noexcept
    {
        // Integrate the music reference through the actual display tree,
        // including the terminal low-pass remainder and the Nyquist band.
        constexpr double twoPi = 6.283185307179586;
        constexpr int steps = 768;
        const double stride = std::pow(sampleRate * 0.5 / 8.0, 1.0/steps);
        double hz = 8.0*std::sqrt(stride);
        std::array<double, SpectrumFrame::bands> energy {};
        for (int i = 0; i < steps; ++i, hz *= stride)
        {
            double power = hz * std::pow(10.0, 0.1*musicReferenceDensityDb(hz));
            double omega = twoPi*hz/sampleRate;
            for (int band = 0; band < SpectrumFrame::bands-1; ++band)
            {
                double low = 0.5;
                for (int tap = 0; tap < 4; ++tap)
                    low += 2.0*HalfBandDecimator::sides[tap]*std::cos((7-2*tap)*omega);
                const double high = 1.0-low;
                energy[band] += power*high*high;
                power *= low*low;
                omega *= 2.0;
            }
            energy.back() += power;
        }
        const double anchor = *std::max_element(energy.begin(), energy.end());
        for (int band = 0; band < SpectrumFrame::bands; ++band)
            musicReferenceDb[band] = static_cast<float>(10.0*std::log10(energy[band]/anchor));
    }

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
    SpectrumFrame::Powers musicReferenceDb {};
    std::array<Tap, SpectrumFrame::stageCount> taps {};
    double sampleRate = 48000.0;
    unsigned frameRate = 0;
    int channels = 0, interval = 1, position = 0;
};
}
