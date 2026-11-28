#pragma once

#include "../DSP/HistoryQueue.h"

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
             a.excludedFromWindow, mix(a.limiterReductionDb, b.limiterReductionDb) };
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
}
