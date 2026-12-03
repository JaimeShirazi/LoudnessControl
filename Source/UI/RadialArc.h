#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

namespace loudness::ui
{
// JUCE angles start at twelve o'clock and increase clockwise.
struct RadialArc
{
    static constexpr float pi = 3.14159265358979323846f, turn = 2.0f*pi;
    float start = pi, sweep = turn;

    static RadialArc half(bool top, float radius, float thickness) noexcept
    {
        // Leave a visible slit after allowing for both rounded stroke caps.
        const float gap = std::asin(std::clamp(0.95f*thickness/std::max(radius, 0.001f), 0.0f, 0.6f));
        return top ? RadialArc { -pi*0.5f+gap, pi-2.0f*gap }
                   : RadialArc { 1.5f*pi-gap, -(pi-2.0f*gap) };
    }

    std::pair<float, float> interval(float amount) const noexcept
    {
        const float tip = start + sweep * std::clamp(amount, 0.0f, 1.0f);
        return { std::min(start, tip), std::max(start, tip) };
    }

    // Integrate a triangular angular blur across the actual rounded arc.
    float coverage(float angle, float amount, float cap, float blur) const noexcept
    {
        if (amount <= 0.0f) return 0.0f;
        const float span = std::abs(sweep)*amount;
        const float halfWidth = std::min(pi, 0.5f*span + cap);
        if (halfWidth >= pi) return 1.0f;
        const float centre = start + 0.5f*sweep*amount;
        const float distance = std::abs(std::remainder(angle-centre, turn));
        const auto cdf = [blur](float x)
        {
            const float u = std::clamp(x/blur, -1.0f, 1.0f);
            return u < 0.0f ? 0.5f*(u+1.0f)*(u+1.0f) : 1.0f-0.5f*(1.0f-u)*(1.0f-u);
        };
        return cdf(halfWidth-distance)-cdf(-halfWidth-distance) + cdf(halfWidth+distance-turn);
    }
};
}
