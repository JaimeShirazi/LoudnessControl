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
    struct Output { Stereo audio {}, before {}; float independence = 0.0f; HistoryTap history {}; };
    Output push(const AudioPoint&) noexcept;
    // Bulk scans are cheaper when a whole tile is guaranteed to fit inside this
    // callback. A tile spanning callbacks always keeps the short-slice schedule.
    void beginBlock(int samples) noexcept
    {
        bulkEnd = samples >= 2 * size ? index + (static_cast<std::int64_t>(pos) + samples) / size : index;
    }
    int latency() const noexcept { return (3 + tuning::limiterPreviewTiles) * size; }

private:
    static constexpr int phases = tuning::peakPhases - 1; // original samples are checked directly
    static constexpr int count = tuning::limiterPreviewTiles + 6;
    // Pad to a whole SIMD vector; the extra phase stays zero.
    static constexpr int paddedPhases = (phases + 7) / 8 * 8;
    using Phases = std::array<double, paddedPhases>;
    struct Shares { double left, right; };
    using Pair = std::array<double, 2>;
    struct Tile
    {
        std::vector<Output> points;
        std::array<std::vector<Shares>, 2> parts;
        double peak = 0.0, ceiling = std::numeric_limits<double>::infinity();
        double speed = 0.0, independence = 0.0, linkedGain = 1.0;
        Pair channelPeak {}, bound {1.0, 1.0}, gain {1.0, 1.0}, applied {1.0, 1.0};
        double maxStep = 0.0;
    };
    struct Filtered { Phases left {}, right {}; };
    struct Kernel
    {
        std::vector<Phases> weights;
        double norm = 1.0, stepNorm = 0.0;
    };
    Tile& at(std::int64_t n) noexcept { return tiles[n < 0 ? count - 1 : static_cast<std::size_t>(n % count)]; }
    void finishTile() noexcept;
    // Bounds are gathered as input arrives. A later ceiling edit may invalidate
    // a cheap rejection; retain its proof so only those slices need revisiting.
    struct Slice { double skippedCross = 0.0, skippedInside = 0.0; };
    struct Scan
    {
        std::vector<Slice> slices;
        Pair crossingPeak {}, insidePeak {};
        double skippedCross = 0.0, skippedInside = 0.0;
    };
    void scanSlice(int first, int last) noexcept;
    void measure(const Kernel&, Scan&, const Tile&, const Tile&, int first, int last,
                 bool crossing, bool inside) noexcept;
    void applyBounds(Tile& previous, Tile& current, Tile& next) noexcept;
    Filtered filter(const Shares*, const Phases* kernel, int length) const noexcept;
    void render(std::int64_t n) noexcept;

    // One existing preview tile stages audio while adjacent short peak groups
    // establish continuous gain anchors. Lane 2 follows the linked stereo peak.
    static constexpr int groups = tuning::limiterGroups;
    using Depth = std::array<double, 3>;
    struct GroupPosition { double tileFraction, groupFraction; int group; bool last; };
    struct Ballistics { double crest, attack, release; };
    void observe(const AudioPoint&, int node, bool groupEnd) noexcept;
    std::vector<GroupPosition> positions;
    std::vector<AudioPoint> pending;
    std::array<Depth, 2 * groups> depthAnchors {};
    Pair demand {}, previousDemand {};
    Depth crest {}, body {};
    Ballistics shortResponse {}, longResponse {};

    std::array<Kernel, 2> kernels;
    std::array<Scan, 2> scans;
    std::array<Tile, count> tiles;
    std::vector<Output> ready;
    Ramp envelopeEnabled;
    double tileSeconds = 0.0, reserve = 1.0;
    int size = 0, channels = 0, pos = 0, fadeSamples = 1;
    std::int64_t index = 0, bulkEnd = 0;
    bool bulk = false;
};
}
