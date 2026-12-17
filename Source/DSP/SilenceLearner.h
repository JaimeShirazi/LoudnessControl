#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace loudness::dsp
{
// Finds a quiet level that recurs in gaps within the programme. Each candidate
// must also leave a sparsely occupied band between those gaps and foreground.
// Observations are 50 ms K-weighted input levels.
class SilenceLearner
{
public:
    static constexpr auto noThreshold = std::numeric_limits<std::int8_t>::min();

    void push(double lufs) noexcept
    {
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            const double ceiling = minimumCeiling + 2.0 * static_cast<double>(i);
            candidates[i].observe(lufs, ceiling);
        }

        std::uint64_t best = 0;
        for (const auto& candidate : candidates)
            if (candidate.confident()) best = std::max(best, candidate.confirmed);

        threshold = noThreshold;
        if (best == 0) return;
        for (const auto& candidate : candidates)
            if (static_cast<double>(candidate.confirmed) >= 0.85 * static_cast<double>(best) && candidate.confident())
            {
                // Allow room for faster detector windows and room-tone variation.
                threshold = static_cast<std::int8_t>(std::ceil(std::max(-100.0, candidate.loudestGap) + 6.0));
                break;
            }
    }

    void breakSequence() noexcept
    {
        for (auto& candidate : candidates) candidate.breakSequence();
    }

    std::int8_t rawThreshold() const noexcept { return threshold; }

private:
    struct Candidate
    {
        void observe(double level, double ceiling) noexcept
        {
            const bool active = level >= ceiling + 14.0;
            if (level <= ceiling)
            {
                if (haveForeground) ++quiet;
                if (length == 0)
                {
                    precededByForeground = (recent & (recent - 1u)) != 0;
                    peak = level;
                    wait = 0;
                }
                peak = std::max(peak, level);
                length = std::min(length + 1, 71);
            }
            else
            {
                if (length > 0)
                {
                    if (precededByForeground && length >= 3 && length <= 70)
                    {
                        pending = length;
                        wait = 5;
                        resumed = 0;
                    }
                    length = 0;
                }
                if (wait > 0)
                {
                    --wait;
                    if (active && ++resumed == 2)
                    {
                        ++gaps;
                        confirmed += static_cast<unsigned>(pending);
                        loudestGap = std::max(loudestGap, peak);
                        wait = 0;
                    }
                }

                if (active)
                {
                    haveForeground = true;
                    ++foreground;
                    interiorQuiet = quiet;
                    interiorMiddle = middle;
                }
                else if (haveForeground) ++middle;
            }
            recent = ((recent << 1) | static_cast<unsigned>(active)) & 31u;
        }

        void breakSequence() noexcept
        {
            quiet = interiorQuiet;
            middle = interiorMiddle;
            haveForeground = precededByForeground = false;
            recent = 0;
            length = wait = 0;
        }

        bool confident() const noexcept
        {
            const auto frames = foreground + interiorQuiet + interiorMiddle;
            return gaps >= 3 && confirmed >= 12 && foreground >= 30
                && static_cast<double>(confirmed) >= 0.4 * static_cast<double>(interiorQuiet)
                && static_cast<double>(interiorMiddle) <= 0.18 * static_cast<double>(frames);
        }

        double peak = -121.0, loudestGap = -121.0;
        std::uint64_t foreground = 0, quiet = 0, middle = 0, interiorQuiet = 0, interiorMiddle = 0;
        std::uint64_t gaps = 0, confirmed = 0;
        unsigned recent = 0;
        int length = 0, wait = 0, resumed = 0, pending = 0;
        bool haveForeground = false, precededByForeground = false;
    };

    static constexpr double minimumCeiling = -100.0;
    std::array<Candidate, 36> candidates {}; // 2 LU steps through -30 LUFS.
    std::int8_t threshold = noThreshold;
};
}
