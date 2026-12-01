#pragma once

#include "DspSupport.h"

namespace loudness::dsp
{
// Feed-forward parallel excitation. A zero send for either end is silent;
// no part of the equaliser or its loudness match depends on this generator.
class BandwidthExtension
{
public:
    void prepare(double rate) noexcept;
    void reset() noexcept { states = {}; }
    double generate(double input, int ch, double lowSend, const std::array<double, 2>& trebleSends) noexcept;

private:
    struct TrebleFilters
    {
        BiquadCoefficients donorHigh {}, donorLow1 {}, donorLow2 {}, receiveHigh {}, receiveLow {};
        bool available = false;
    };
    struct TrebleState
    {
        std::array<double, 2> donorHigh {}, donorLow1 {}, donorLow2 {}, receiveHigh {}, receiveLow {};
        double peak = 0.0, previous = 0.0;
    };
    struct State
    {
        std::array<double, 2> bodyHigh {}, bodyLow {}, bassHigh {}, bassLow {};
        double bodyPeak = 0.0;
        std::array<TrebleState, 2> treble {};
    };
    std::array<State, 2> states {};
    BiquadCoefficients bodyHigh {}, bodyLow {}, bassHigh {}, bassLow {};
    std::array<TrebleFilters, 2> treble {};
    double decay = 0.0;
};
}
