#pragma once

#include <algorithm>
#include <cmath>

namespace loudness::ui
{
struct LayoutScale
{
    double effective = 1.0;
    int logicalWidth = 0;
    int logicalHeight = 0;

    static LayoutScale calculate(int width, int height, int minimumWidth,
                                 int minimumHeight, double baseScale)
    {
        if (width <= 0 || height <= 0 || minimumWidth <= 0 || minimumHeight <= 0
            || baseScale <= 0.0)
            return {};
        const auto scale = std::min({ baseScale, static_cast<double>(width) / minimumWidth,
                                      static_cast<double>(height) / minimumHeight });
        // Round down so the logical content never extends past the viewport.
        // Protect exact minimums from floating-point rounding at a fit boundary.
        return { scale,
            std::max(minimumWidth, static_cast<int>(std::floor(width / scale + 1.0e-8))),
            std::max(minimumHeight, static_cast<int>(std::floor(height / scale + 1.0e-8))) };
    }
};
}
