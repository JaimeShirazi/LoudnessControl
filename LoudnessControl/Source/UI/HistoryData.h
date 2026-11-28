#pragma once

#include <algorithm>
#include <cmath>

namespace loudness::ui::history
{
struct Controls
{
    float target, silence, pregain, downward, upward;
    bool silenceEnabled;
};

// All levels are in LUFS. Time is measured in seconds on a monotonic clock.
// Store the result at capture time, so automation doesn't rewrite past samples.
struct Sample
{
    double time;
    float input, adjusted, output;
};

// Preview only: instantaneous correction in loudness space, not audio DSP.
inline Sample evaluate(double time, float input, const Controls& controls) noexcept
{
    const float adjusted = input + controls.pregain;
    const float error = controls.target - adjusted;
    const float downward = std::clamp(controls.downward * 0.01f, 0.0f, 1.0f);
    const float upward = std::clamp(controls.upward * 0.01f, 0.0f, 1.0f);
    const float silence = std::min(controls.silence, controls.target);

    float gain = error * downward;
    if (error > 0.0f)
    {
        const float upwardError = controls.silenceEnabled
            ? controls.target - std::max(adjusted, silence)
            : error;
        gain = upwardError * upward;
    }

    return { time, input, adjusted, adjusted + gain };
}

inline Sample interpolate(const Sample& a, const Sample& b, double t) noexcept
{
    const auto mix = [t](float x, float y)
    {
        return static_cast<float>(x + (static_cast<double>(y) - x) * t);
    };
    return { a.time + (b.time - a.time) * t,
             mix(a.input, b.input), mix(a.adjusted, b.adjusted), mix(a.output, b.output) };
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
