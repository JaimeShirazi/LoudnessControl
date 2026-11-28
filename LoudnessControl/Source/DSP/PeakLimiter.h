#pragma once

#include "DspSupport.h"
#include "DspTuning.h"
#include <cstdint>
#include <vector>

namespace loudness::dsp
{
class PeakLimiter
{
public:
    void prepare(double rate, int channels, int tileSamples);
    void reset() noexcept;
    // The two values refer to the same source sample, across the entire limiter delay.
    struct Output { Stereo audio {}; float preLimiterPeak = 0.0f; };
    Output push(const AudioPoint&) noexcept;
    int latency() const noexcept { return (3 + tuning::limiterPreviewTiles) * size; }

private:
    static constexpr int phases = tuning::peakPhases - 1; // original samples are checked directly
    static constexpr int count = tuning::limiterPreviewTiles + 6;
    using Phases = std::array<double, phases>;
    struct Shares { double left, right; };
    struct Point { Stereo audio {}; float preLimiterPeak = 0.0f; std::array<Shares, 2> parts {}; };
    struct Tile
    {
        std::vector<Point> points;
        double peak = 0.0, ceiling = std::numeric_limits<double>::infinity();
        double speed = 0.0, bound = 1.0, gain = 1.0;
    };
    struct Filtered { Phases left {}, right {}; };
    Tile& at(std::int64_t n) noexcept { return tiles[n < 0 ? count - 1 : static_cast<std::size_t>(n % count)]; }
    void finishTile() noexcept;
    void constrain(const std::vector<Phases>&, Tile& previous, Tile& current, Tile& next) noexcept;
    Filtered filter(const Tile&, int channel, int position, const Phases* kernel, int length) const noexcept;
    void render(std::int64_t n) noexcept;

    std::array<std::vector<Phases>, 2> kernels;
    std::array<Tile, count> tiles;
    std::vector<Output> ready;
    Ramp clipEnabled;
    double tileSeconds = 0.0, reserve = 1.0, kernelNorm = 1.0, lastCeiling = 1.0;
    int size = 0, channels = 0, pos = 0, fadeSamples = 1;
    std::int64_t index = 0;
};
}
