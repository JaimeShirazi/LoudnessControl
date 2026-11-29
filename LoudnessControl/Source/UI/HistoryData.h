#pragma once

#include "../DSP/HistoryQueue.h"
#include "../DSP/DspTuning.h"
#include <algorithm>
#include <cmath>

namespace loudness::ui::history
{
// Geometry helpers only; no loudness or gain calculation belongs in the UI.
using Sample = dsp::HistorySample;

inline Sample interpolate(const Sample& a, const Sample& b, double t) noexcept
{
    const auto mix = [t](float x, float y)
    {
        return static_cast<float>(x + (static_cast<double>(y) - x) * t);
    };
    return { a.time + (b.time - a.time) * t,
             mix(a.input, b.input), mix(a.adjusted, b.adjusted), mix(a.output, b.output),
             a.excludedFromWindow, b.limiterReductionDb, a.programmePresent || b.programmePresent };
}

// Split a linearly interpolated segment exactly where correction changes sign.
// Each emitted segment is entirely upward, downward, or uncorrected.
// This prevents self-intersecting fill polygons and overlapping base fills.
template <typename Callback>
void splitAtCorrectionCrossing(const Sample& a, const Sample& b, Callback&& callback)
{
    const double da = static_cast<double>(a.output) - a.adjusted;
    const double db = static_cast<double>(b.output) - b.adjusted;
    if ((da < 0.0 && db > 0.0) || (da > 0.0 && db < 0.0))
    {
        auto crossing = interpolate(a, b, da / (da - db));
        crossing.output = crossing.adjusted;
        callback(a, crossing);
        callback(crossing, b);
    }
    else
        callback(a, b);
}

inline constexpr double windowSeconds = 10.0;
inline constexpr double maximumGap = 0.25;

// The right edge follows audio time with a small display-only reservoir.
// It can drain to the final real frame when callbacks stop.
struct PresentationClock
{
    static constexpr double delay = 0.075;
    double time = 0.0, lastWall = 0.0, lastNewest = 0.0, reservoir = delay;
    bool started = false;

    void advance(double wall, double newest) noexcept
    {
        const double dt = std::max(0.0, wall - lastWall);
        const double batch = newest - lastNewest;
        if (started && batch > 0.0 && batch <= maximumGap)
        {
            // Size the reserve for the observed audio delivery cadence. Grow on
            // a large batch; decay slowly so alternating host blocks stay smooth.
            const double wanted = std::clamp(batch * 1.25 + 1.0 / 60.0, delay, 0.22);
            reservoir = wanted >= reservoir ? wanted : wanted + (reservoir - wanted) * std::exp(-batch / 2.0);
        }
        const double backlog = newest - time;
        if (!started || newest < lastNewest || newest - lastNewest > maximumGap
            || backlog > 2.0 * maximumGap)
            time = newest - reservoir;
        else
        {
            // A bounded phase correction tracks clock drift and variable batches.
            const double rate = std::clamp(1.0 + 4.0 * (backlog - reservoir), 0.8, 1.4);
            time = std::min(newest, time + rate * std::min(dt, 0.05));
        }
        started = true;
        lastWall = wall;
        lastNewest = newest;
    }
};

struct LevelRange
{
    explicit LevelRange(float target) : low(target), high(target) {}
    float low, high, reduction = 0.0f;
    bool hasProgramme = false;
    void include(const Sample& s) noexcept
    {
        if (!s.programmePresent) return;
        for (float v : { s.input, s.adjusted, s.output })
            if (v > static_cast<float>(dsp::tuning::estimatorFloorLufs) + 0.01f)
            {
                hasProgramme = true;
                low = std::min(low, v);
                high = std::max(high, v);
            }
    }
};

struct Scale
{
    float low = -26.0f, high = -2.0f;
    bool seeded = false;
    bool advance(const LevelRange& r, double dt) noexcept
    {
        const float range = r.high - r.low;
        const float pad = std::max(2.0f, 0.09f * range);
        // The limiter uses the same vertical distance for a dB as the LUFS grid
        // uses for a LU, measured downwards from the zero-reduction edge.
        const float span = std::max({ 12.0f, range + 2.0f * pad, r.reduction + pad });
        const float centre = 0.5f * (r.low + r.high);
        const auto follow = [dt](float current, float goal, bool expanding)
        {
            if (std::abs(current - goal) < 0.025f) return goal;
            const double alpha = -std::expm1(-dt / (expanding ? 0.085 : 0.85));
            return static_cast<float>(current + alpha * (goal - current));
        };
        const float bottom = centre - span * 0.5f, top = centre + span * 0.5f;
        if (r.hasProgramme && !seeded)
        {
            // Fit the first real picture immediately; later changes glide.
            seeded = true;
            low = bottom;
            high = top;
            return true;
        }
        const float l = follow(low, bottom, bottom < low), h = follow(high, top, top > high);
        const bool changed = l != low || h != high;
        low = l;
        high = h;
        return changed;
    }

    int tickStep(float height, int previous) const noexcept
    {
        const float perLu = height / (high - low);
        if (previous > 0 && previous * perLu >= 32.0f && previous * perLu <= 72.0f) return previous;
        for (int step : { 1, 2, 3, 6, 12, 24, 48, 96, 192 })
            if (step * perLu >= 40.0f) return step;
        return 384;
    }
};

// Both render passes use exactly the visible portion of each contiguous segment.
// Reduction belongs to (a.time, b.time], and exclusion is held from a.time.
template <typename Samples, typename Callback>
void visibleSegments(const Samples& samples, double right, Callback&& visit)
{
    const double left = right - windowSeconds;
    for (std::size_t i = 1; i < samples.size(); ++i)
    {
        const auto& a = samples[i - 1];
        const auto& b = samples[i];
        if (a.time >= right) break;
        if (b.time <= left || b.followsDrop || b.time - a.time > maximumGap) continue;
        const auto clip = [&](double t) { return interpolate(a, b, (t - a.time) / (b.time - a.time)); };
        visit(a.time < left ? clip(left) : a, b.time > right ? clip(right) : b, b.limiterReductionDb);
    }
}

// Intersect the input trace with equally spaced screen columns. A shared vertex
// is owned by the interval to its right, so dots never double up at a join.
template <typename Callback>
void dotColumns(float origin, float x0, float x1, float y0, float y1, Callback&& draw)
{
    if (x1 <= x0) return;
    constexpr float pitch = 5.0f;
    const int first = static_cast<int>(std::ceil((x0 - origin) / pitch));
    for (int k = first; ; ++k)
    {
        const float x = origin + static_cast<float>(k) * pitch;
        if (x >= x1) break;
        draw(x, y0 + (y1 - y0) * ((x - x0) / (x1 - x0)));
    }
}
}
