#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace loudness::dsp
{
struct BiquadCoefficients { double b0, b1, b2, a1, a2; };

using Stereo = std::array<float, 2>;

struct AudioPoint
{
    Stereo audio {};
    float ceiling = 0.0f;       // linear amplitude; zero disables limiting
    float limiterSpeed = 0.0f;  // 0..1
};

inline double fromDb(double db) noexcept { return std::pow(10.0, db / 20.0); }

inline float finiteFloat(double x) noexcept
{
    constexpr double limit = std::numeric_limits<float>::max();
    return static_cast<float>(std::clamp(x, -limit, limit));
}

// Retargeting to the same value leaves the sample clock alone across host blocks.
class Ramp
{
public:
    void set(double value, int ticks, bool initialise = false) noexcept
    {
        if (initialise) { current = target = value; remaining = 0; return; }
        if (value == target) return;
        target = value;
        remaining = std::max(1, ticks);
        step = (target - current) / remaining;
    }

    double next() noexcept
    {
        if (remaining > 0)
            current = --remaining == 0 ? target : current + step;
        return current;
    }

private:
    double current = 0.0, target = 0.0, step = 0.0;
    int remaining = 0;
};
}
