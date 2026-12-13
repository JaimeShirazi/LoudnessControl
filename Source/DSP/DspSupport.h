#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace loudness::dsp
{
// Power density of the fixed music reference, relative to 1 kHz.
inline double musicReferenceDensityDb(double hz) noexcept
{
    const double mid = -5.0*std::log2(std::clamp(hz, 85.0, 4000.0) / 1000.0);
    return mid + 13.0*std::min(0.0, std::log2(hz/85.0))
               - 8.5*std::max(0.0, std::log2(hz/4000.0));
}
struct BiquadCoefficients { double b0, b1, b2, a1, a2; };

inline double filterSample(double input, const BiquadCoefficients& c, std::array<double, 2>& state) noexcept
{
    const double y = c.b0 * input + state[0];
    state[0] = c.b1 * input - c.a1 * y + state[1];
    state[1] = c.b2 * input - c.a2 * y;
    return y;
}

using Stereo = std::array<float, 2>;

// Symmetric 15-tap half-band FIR. Each stage contributes seven samples
// of delay at its own input rate before decimating by two.
struct HalfBandDecimator
{
    static constexpr int delaySamples = 7;
    static constexpr std::array<double, 4> sides { -0.00067568, 0.01270625, -0.06267969, 0.30064912 };
    std::array<double, 16> delay {};
    int write = 0;

    bool push(double& x, double* high = nullptr) noexcept
    {
        const int newest = write;
        delay[newest] = x;
        write = (write + 1) & 15;
        if (write & 1) return false;
        double sum = 0.0;
        for (int i = 0; i < 4; ++i)
            sum += sides[i] * (delay[(newest + 16 - 2*i) & 15] + delay[(newest + 2 + 2*i) & 15]);
        const double centre = delay[(newest + 9) & 15];
        x = 0.5 * centre + sum;
        if (high != nullptr) *high = centre - x;
        return true;
    }
};

struct KWeighting
{
    using Coefficients = std::array<BiquadCoefficients, 2>;
    std::array<std::array<double, 2>, 2> shelf {}, highPass {};

    double weighted(double x, int ch, const Coefficients& c) noexcept
    {
        return filterSample(filterSample(x, c[0], shelf[ch]), c[1], highPass[ch]);
    }

    double power(const Stereo& x, int channels, const Coefficients& c) noexcept
    {
        double sum = 0.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const double y = weighted(x[ch], ch, c);
            sum += y*y;
        }
        return sum;
    }
};

struct HistoryTap
{
    Stereo beforeCompression {}, afterRegularCompression {};
    float silenceMix = 0.0f;
    bool pregainActive = false;
    Stereo beforeTonal {}, afterTonal {};
};

struct AudioPoint
{
    Stereo audio {};
    float ceiling = 0.0f;       // linear amplitude; zero disables limiting
    float limiterSpeed = 0.0f;  // 0..1
    float stereoIndependence = 0.0f;
    HistoryTap history {};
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
    double getCurrent() const noexcept { return current; }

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
