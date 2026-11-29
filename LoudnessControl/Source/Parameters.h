#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace loudness::parameters
{
// Keep IDs, order, version hints and ranges stable once a plugin is released.
// These are actual parameter units, not normalised host values.
enum class DialId { target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed };
enum class ToggleId { silenceEnabled, limiterEnabled, limiterSpeedLinked, sidechain };

struct DialSpec
{
    const char* id;
    const char* name;
    const char* units;
    float minimum, maximum, defaultValue;
};

inline constexpr std::array<DialSpec, 8> dials {{
    { "target",        "Target Loudness",  "LUFS", -70.0f,   0.0f, -14.0f },
    { "speed",         "Algorithm Speed",  "%",      0.0f, 100.0f,  50.0f },
    { "downward",      "Downward Compression", "%",  0.0f, 100.0f,  50.0f },
    { "upward",        "Upward Compression",   "%",  0.0f, 100.0f,  50.0f },
    { "silence",       "Silence Threshold", "LUFS", -100.0f,  0.0f, -40.0f },
    { "pregain",       "Pregain",          "dB",    -12.0f,  12.0f,   0.0f },
    { "limiterTarget", "Limiter Target",   "dB",    -12.0f,   0.0f,  -1.0f },
    { "limiterSpeed",  "Limiter Speed",    "%",      0.0f, 100.0f,  50.0f }
}};

struct ToggleSpec
{
    const char* id;
    const char* name;
    bool defaultValue;
    int versionHint = 1;
};

inline constexpr std::array<ToggleSpec, 4> toggles {{
    { "silenceEnabled",    "Silence Threshold Enabled", true },
    { "limiterEnabled",    "Limiter Enabled",           true },
    { "limiterSpeedLinked", "Limiter Speed Linked",     true },
    { "sidechain",         "Sidechain",                 false, 2 }
}};

constexpr const DialSpec& spec(DialId id) noexcept { return dials[static_cast<std::size_t>(id)]; }
constexpr const ToggleSpec& spec(ToggleId id) noexcept { return toggles[static_cast<std::size_t>(id)]; }

// Resolve dependent values without modifying either automation lane.
template <typename T>
constexpr T effectiveSilence(T silence, T target) noexcept { return std::min(silence, target); }

template <typename T>
constexpr T effectiveLimiterSpeed(T independent, T algorithm, bool linked) noexcept
{
    return linked ? algorithm : independent;
}

// DSP-facing values in physical units. Dependent values are already resolved.
struct Values
{
    float target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed;
    bool silenceEnabled, limiterEnabled, limiterSpeedLinked;
    bool sidechain = false;
};
}
