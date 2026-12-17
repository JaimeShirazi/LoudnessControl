#pragma once

#include "DspSupport.h"
#include "DspTuning.h"
#include "HistoryQueue.h"

namespace loudness::dsp
{
class OutputHistoryMeter
{
public:
    void prepare(double sampleRate, int hopSize, int channelCount, const KWeighting::Coefficients& c) noexcept
    {
        rate = sampleRate;
        hop = hopSize;
        channels = channelCount;
        coefficients = c;
        reset();
    }

    void reset() noexcept
    {
        filters = {};
        window = {};
        partial = {};
        position = write = filled = 0;
        untilFrame = 0.0;
        intervalGain = 1.0;
        intervalDelta = false;
        lastPresent = false;
    }

    void push(const Stereo& dry, const Stereo& pre, const Stereo& post, const Stereo& programme,
              double wetShare, const HistoryTap& tap, double limiterGain, bool deltaMonitoring, std::uint64_t sourceSample,
              HistoryQueue& queue, Playback playback) noexcept
    {
        // Apply the same dry/bypass blend to both compression taps. In particular,
        // phase cancellation in a parallel mix cannot be inferred by interpolating LUFS.
        Stereo before = pre, after = post, regular = tap.afterRegularCompression;
        Stereo beforeTonal = tap.beforeTonal, afterTonal = tap.afterTonal;
        if (wetShare != 1.0)
            for (int ch = 0; ch < channels; ++ch)
            {
                before[ch] = static_cast<float>((1.0-wetShare)*dry[ch] + wetShare*pre[ch]);
                regular[ch] = static_cast<float>((1.0-wetShare)*dry[ch] + wetShare*regular[ch]);
                after[ch] = static_cast<float>((1.0-wetShare)*dry[ch] + wetShare*post[ch]);
                beforeTonal[ch] = static_cast<float>((1.0-wetShare)*dry[ch] + wetShare*beforeTonal[ch]);
                afterTonal[ch] = static_cast<float>((1.0-wetShare)*dry[ch] + wetShare*afterTonal[ch]);
            }
        partial.energy[0] += filters[0].power(before, channels, coefficients);
        partial.energy[1] += filters[1].power(after, channels, coefficients);
        partial.energy[2] += filters[2].power(programme, channels, coefficients);
        partial.energy[3] += filters[3].power(regular, channels, coefficients);
        partial.energy[4] += filters[4].power(beforeTonal, channels, coefficients);
        partial.energy[5] += filters[5].power(afterTonal, channels, coefficients);
        partial.present |= dry[0] != 0.0f || dry[1] != 0.0f
                        || std::abs(programme[0]) > 1.0e-6f || std::abs(programme[1]) > 1.0e-6f;
        partial.silence += tap.silenceMix * wetShare;
        partial.pregain += tap.inputTrim != 1.0 && wetShare > 0.0;
        intervalGain = std::min(intervalGain, limiterGain);
        intervalDelta |= deltaMonitoring;
        if (++position != hop) return;
        position = 0;
        window[write] = partial;
        partial = {};
        write = (write+1) % tuning::meterHops;
        filled = std::min(filled+1, tuning::meterHops);
        untilFrame -= hop;
        if (untilFrame > 0.0) return;
        untilFrame += rate / tuning::historyHz;

        Bin total {};
        for (const auto& bin : window)
        {
            for (std::size_t i = 0; i < total.energy.size(); ++i) total.energy[i] += bin.energy[i];
            total.silence += bin.silence;
            total.pregain += bin.pregain;
            total.present |= bin.present;
        }
        const double count = filled * hop;
        const auto level = [count](double energy)
        {
            return static_cast<float>(std::max(tuning::estimatorFloorLufs,
                -0.691 + 10.0*std::log10(std::max(1.0e-30, energy/count))));
        };
        const float reduction = intervalGain < 1.0 - 2.0*std::numeric_limits<float>::epsilon()
            ? static_cast<float>(-20.0*std::log10(std::max(intervalGain, 1.0e-38))) : 0.0f;
        if (playback == Playback::playing || total.present || lastPresent)
        {
            if (queue.publish({ static_cast<double>(sourceSample)/rate, level(total.energy[0]), level(total.energy[1]),
                                level(total.energy[2]), reduction, static_cast<float>(total.silence/count),
                                static_cast<float>(total.pregain/count), total.present, false, level(total.energy[3]), intervalDelta,
                                level(total.energy[4]), level(total.energy[5]) }))
            {
                intervalGain = 1.0;
                intervalDelta = false;
            }
        }
        else { intervalGain = 1.0; intervalDelta = false; }
        lastPresent = total.present;
    }

private:
    struct Bin { std::array<double, 6> energy {}; double silence = 0.0, pregain = 0.0; bool present = false; };
    std::array<KWeighting, 6> filters {};
    KWeighting::Coefficients coefficients {};
    std::array<Bin, tuning::meterHops> window {};
    Bin partial {};
    int hop = 1, channels = 0, write = 0, position = 0, filled = 0;
    double rate = 48000.0, untilFrame = 0.0, intervalGain = 1.0;
    bool intervalDelta = false;
    bool lastPresent = false;
};
}
