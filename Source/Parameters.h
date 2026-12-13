#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace loudness::parameters
{
// Keep IDs, order, version hints and ranges stable once a plugin is released.
// These are actual parameter units, not normalised host values.
enum class DialId { target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed,
                    silenceCompress, stereoIndependence, spectralIndependence, wetMix };
enum class ToggleId { silenceEnabled, limiterEnabled, limiterSpeedLinked, sidechain, silenceCompressLinked, bandwidthExtension };

struct DialSpec
{
    const char* id;
    const char* name;
    const char* units;
    float minimum, maximum, defaultValue;
    int versionHint = 1;
};

inline constexpr float pregainWorkingLimit = 32.0f;

inline constexpr std::array<DialSpec, 12> dials {{
    { "target",        "Target Loudness",  "LUFS", -70.0f,   0.0f, -14.0f },
    { "speed",         "Algorithm Speed",  "%",      0.0f, 100.0f,  50.0f },
    { "downward",      "Downward Compression", "%",  0.0f, 100.0f,  50.0f },
    { "upward",        "Upward Compression",   "%",  0.0f, 100.0f,  50.0f },
    { "silence",       "Silence Threshold", "LUFS", -100.0f,  0.0f, -40.0f },
    { "pregain",       "Pregain",          "dB",    -48.0f,  48.0f,   0.0f },
    { "limiterTarget", "Limiter Target",   "dB",    -12.0f,   0.0f,  -1.0f },
    { "limiterSpeed",  "Limiter Speed",    "%",      0.0f, 100.0f,  50.0f },
    { "silenceCompress", "Silence Compression", "%", -100.0f, 100.0f, 50.0f, 3 },
    { "stereoIndependence", "Spatial Balance", "%", 0.0f, 100.0f, 0.0f, 3 },
    { "spectralIndependence", "Spectral Independence", "%", 0.0f, 100.0f, 0.0f, 3 },
    { "wetMix", "Wet Mix", "%", 0.0f, 100.0f, 100.0f, 3 }
}};

struct ToggleSpec
{
    const char* id;
    const char* name;
    bool defaultValue;
    int versionHint = 1;
    bool isPercent = false;
};

inline constexpr std::array<ToggleSpec, 6> toggles {{
    { "silenceEnabled",    "Silence Threshold Amount", true, 1, true },
    { "limiterEnabled",    "Limiter Amount",            true, 1, true },
    { "limiterSpeedLinked", "Limiter Speed Linked",     true },
    { "sidechain",         "Sidechain",                 false, 2 },
    { "silenceCompressLinked", "Silence Compression Linked", true, 3 },
    { "bandwidthExtension", "Generate Missing Bandwidth", true, 4, true }
}};

constexpr const DialSpec& spec(DialId id) noexcept { return dials[static_cast<std::size_t>(id)]; }
constexpr const ToggleSpec& spec(ToggleId id) noexcept { return toggles[static_cast<std::size_t>(id)]; }

// New lanes are appended as a generation so older host parameter indices stay stable.
enum class SpeedId : std::size_t { split, cut, lift, linkUp };
struct SpeedSpec { const char* id; const char* name; bool isPercent; };
inline constexpr std::array<SpeedSpec, 4> speedControls {{
    { "splitSpeed", "Split Algorithm Speed", false },
    { "downwardSpeed", "Downward Compression Speed", true },
    { "upwardSpeed", "Upward Compression Speed", true },
    { "limiterLinkUp", "Link Limiter to Upward Speed", false }
}};
inline constexpr float sharedSpeedLane = -1.0f;
inline constexpr float maxDirectionalSpeed = 100.0f;

constexpr float defaultSpeedLane(const SpeedSpec& control) noexcept { return control.isPercent ? sharedSpeedLane : 0.0f; }
constexpr float directionalSpeed(float value, float shared) noexcept { return value < 0.0f ? shared : value; }

// Resolve dependent values without modifying either automation lane.
template <typename T>
constexpr T effectiveSilence(T silence, T target) noexcept { return std::min(silence, target); }

template <typename T>
constexpr T effectiveLimiterSpeed(T independent, T algorithm, bool linked) noexcept
{
    return linked ? algorithm : independent;
}

template <typename T>
constexpr T effectiveSilenceCompress(T independent, T upward, bool linked) noexcept
{
    return linked ? upward : independent;
}

// DSP-facing values in physical units. Dependent values are already resolved.
struct Values
{
    float target, speed, downward, upward, silence, pregain, limiterTarget, limiterSpeed;
    float silenceAmount, limiterAmount; // 0..1
    bool limiterSpeedLinked;
    bool sidechain = false;
    // Percentages, not normalised fractions. Silence compression is signed.
    float silenceCompress = 50.0f;
    float stereoIndependence = 0.0f, spectralIndependence = 0.0f, wetMix = 100.0f;
    bool silenceCompressLinked = true;
    bool deltaMonitoring = false;
    float bandwidthExtension = 1.0f; // 0..1
    bool splitSpeed = false;
    float downwardSpeed = 50.0f, upwardSpeed = 50.0f;

    float cutSpeed() const noexcept { return splitSpeed ? downwardSpeed : speed; }
    float liftSpeed() const noexcept { return splitSpeed ? upwardSpeed : speed; }
    float spectralSpeed() const noexcept { return splitSpeed ? 0.5f*(downwardSpeed + upwardSpeed) : speed; }
};

// Resolve the same raw controls for hosted and offline processing.
template <typename ReadDial, typename ReadToggle, typename ReadSpeed>
Values resolveValues(ReadDial dial, ReadToggle toggle, ReadSpeed lane, bool deltaMonitoring) noexcept
{
    const float target = dial(DialId::target);
    const float speed = dial(DialId::speed);
    const bool split = lane(SpeedId::split) >= 0.5f;
    const float cut = directionalSpeed(lane(SpeedId::cut), speed);
    const float lift = directionalSpeed(lane(SpeedId::lift), speed);
    const float limiterSpeed = 0.4f * (100.0f - speed);
    const float upward = dial(DialId::upward);
    const bool silenceLinked = toggle(ToggleId::silenceCompressLinked) >= 0.5f;
    return { target, speed, dial(DialId::downward), upward,
             effectiveSilence(dial(DialId::silence), target), dial(DialId::pregain),
             dial(DialId::limiterTarget), limiterSpeed,
             toggle(ToggleId::silenceEnabled), toggle(ToggleId::limiterEnabled), true,
             toggle(ToggleId::sidechain) >= 0.5f,
             effectiveSilenceCompress(dial(DialId::silenceCompress), upward, silenceLinked),
             dial(DialId::stereoIndependence), dial(DialId::spectralIndependence),
             dial(DialId::wetMix), silenceLinked, deltaMonitoring, toggle(ToggleId::bandwidthExtension),
             split, cut, lift };
}
}
