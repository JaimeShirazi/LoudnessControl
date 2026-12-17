#pragma once

#include "../Parameters.h"

namespace loudness::ui
{
// Dial entries follow parameters::DialId.
namespace helpText
{
    inline constexpr std::array<const char*, parameters::dials.size()> dials {{
        "help.dial.target",
        "help.dial.speed",
        "help.dial.downward",
        "help.dial.upward",
        "help.dial.silence",
        "help.dial.pregain",
        "help.dial.limiterTarget",
        "help.dial.limiterSpeed",
        "help.dial.silenceCompress",
        "help.dial.spatialBalance",
        "help.dial.tonalBalance",
        "help.dial.wetMix"
    }};
    inline constexpr auto delta = "help.delta";
    inline constexpr auto pregainDelta = "help.pregainDelta";
    inline constexpr auto help = "help.help";
    inline constexpr auto sidechain = "help.sidechain";
    inline constexpr auto settings = "help.settings";
    inline constexpr auto generator = "help.generator";
    inline constexpr auto silence = "help.silence";
    inline constexpr auto silenceLink = "help.silenceLink";
    inline constexpr auto limiter = "help.limiter";
    inline constexpr auto pregainLearning = "help.pregainLearning";
    inline constexpr auto limiterLink = "help.limiterLink";
    inline constexpr auto splitSpeed = "help.splitSpeed";
    inline constexpr auto cutSpeed = "help.cutSpeed";
    inline constexpr auto liftSpeed = "help.liftSpeed";
    inline constexpr auto history = "help.history";
    inline constexpr auto spatialMono = "help.spatialMono";
    inline constexpr auto imaging = "help.imaging";
    inline constexpr auto spectrum = "help.spectrum";
    inline constexpr auto scale = "help.scale";
    inline constexpr auto doneSettings = "help.doneSettings";
    inline constexpr auto revertSettings = "help.revertSettings";
    inline constexpr auto timings = "help.timings";
}
}
