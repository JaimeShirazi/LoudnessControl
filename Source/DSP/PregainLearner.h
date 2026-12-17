#pragma once

#include "DspSupport.h"
#include "SilenceLearner.h"
#include "../Parameters.h"
#include <cstdint>

namespace loudness::dsp
{
class PregainLearner
{
public:
    void prepare(double rate) noexcept
    {
        windowSamples = std::max(1, static_cast<int>(std::lround(rate * 0.1)));
        windowSeconds = windowSamples / rate;
        restartWindow();
    }

    void restartWindow() noexcept
    {
        meter = {};
        powers = {};
        filled = write = samples = 0;
        sum = firstHalf = 0.0;
        breakSilenceSequence();
    }

    void begin(std::uint16_t id, float pregain) noexcept
    {
        session = id;
        preview = pregain;
        previousOffset = 0.0f;
        count = 0.0;
        gate = floorLufs;
        histogram = {};
        silence = {};
        restartWindow();
    }

    std::uint16_t sessionId() const noexcept { return session; }
    float previewDb() const noexcept { return preview; }
    void breakSilenceSequence() noexcept
    {
        silence.breakSequence();
        silenceWindowValid = false;
    }

    std::int8_t rawSilenceThreshold() const noexcept { return silence.rawThreshold(); }

    void followTargetOffset(float offset) noexcept
    {
        constexpr auto limit = parameters::pregainWorkingLimit;
        preview = std::clamp(preview + (offset - previousOffset), std::min(-limit, preview), std::max(limit, preview));
        previousOffset = offset;
    }
    float anchorLufs() const noexcept
    {
        return count > 0.0 ? anchor : std::numeric_limits<float>::quiet_NaN();
    }

    static float recommendation(float target, float anchor) noexcept
    {
        return std::clamp(target - anchor, -parameters::pregainWorkingLimit, parameters::pregainWorkingLimit);
    }

    int rampSamples() const noexcept { return windowSamples; }

    bool push(const Stereo& input, int channels, const KWeighting::Coefficients& weighting,
              const parameters::Values& p, bool canRelyOnDownward) noexcept
    {
        sum += meter.power(input, channels, weighting);
        if (++samples == windowSamples / 2)
        {
            firstHalf = sum;
            if (silenceWindowValid) silence.push(lufs(firstHalf / samples));
        }
        if (samples < windowSamples) return false;

        if (silenceWindowValid) silence.push(lufs((sum - firstHalf) / (windowSamples - windowSamples / 2)));
        silenceWindowValid = true;

        const double recentPower = sum / windowSamples;
        powers[write] = recentPower;
        write = (write + 1) % powers.size();
        samples = 0;
        sum = 0.0;
        if (filled < powers.size() && ++filled < powers.size()) return false;

        double momentaryPower = 0.0;
        for (const auto power : powers) momentaryPower += power;
        const double momentary = lufs(momentaryPower / powers.size());
        if (momentary >= floorLufs)
        {
            auto& bin = histogram[binIndex(momentary)];
            ++bin.count;
            bin.sum += momentary;
            ++count;

            // Keep quiet foreground alongside peaks, while rejecting pauses and
            // low-level noise relative to the loud end of the session.
            gate = std::max(floorLufs, percentile(0.8, 0, count) - 18.0);
            const auto first = binIndex(gate);
            double active = count;
            for (std::size_t i = 0; i < first; ++i) active -= histogram[i].count;
            const auto quiet = percentile(0.2, first, active);
            const auto loud = percentile(0.8, first, active);
            anchor = static_cast<float>(0.5 * (quiet + loud));
        }

        if (count == 0.0) return false;
        const float goal = recommendation(p.target, anchor);
        const float previous = preview;
        if (goal <= preview) preview = goal;
        else
        {
            const double level = std::min(momentary, lufs(recentPower));
            if (level < gate) return false;

            // Only credit compression for audible foreground already in the
            // downward region. A short peak alone cannot relax the rate limit.
            const double down = canRelyOnDownward ? p.downward * 0.01 * p.cutSpeed() * 0.01 : 0.0;
            const double above = std::clamp((level + preview - p.target) / 6.0, 0.0, 1.0);
            const double rise = 3.0 / (1.0 - std::min(0.6, down * above)); // dB per second
            preview = std::min(goal, static_cast<float>(preview + rise * windowSeconds));
        }
        return preview != previous;
    }

private:
    static constexpr double floorLufs = -70.0;
    static constexpr std::size_t bins = 201; // Half-LU bins from -70 to +30.
    struct Bin { double count = 0.0, sum = 0.0; };

    static double lufs(double power) noexcept { return -0.691 + 10.0 * std::log10(std::max(power, 1.0e-12)); }

    static std::size_t binIndex(double level) noexcept
    {
        return static_cast<std::size_t>(std::clamp((level - floorLufs) * 2.0, 0.0, double(bins - 1)));
    }

    double percentile(double fraction, std::size_t first, double population) const noexcept
    {
        double rank = fraction * population;
        for (std::size_t i = first; i < histogram.size(); ++i)
        {
            const auto& bin = histogram[i];
            if (rank < bin.count) return bin.sum / bin.count;
            rank -= bin.count;
        }
        return floorLufs;
    }

    KWeighting meter;
    SilenceLearner silence;
    std::array<double, 4> powers {};
    std::array<Bin, bins> histogram {};
    double windowSeconds = 0.1, sum = 0.0, firstHalf = 0.0, count = 0.0, gate = floorLufs;
    float anchor = 0.0f, preview = 0.0f, previousOffset = 0.0f;
    std::size_t filled = 0, write = 0;
    int samples = 0, windowSamples = 1;
    std::uint16_t session = 0;
    bool silenceWindowValid = false;
};
}
