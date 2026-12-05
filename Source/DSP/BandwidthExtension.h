#pragma once

#include "DspSupport.h"
#include <complex>

namespace loudness::dsp
{
// Parallel, source-driven reconstruction. All analysis and synthesis state is fixed size.
class BandwidthExtension
{
public:
    static constexpr int regions = 3;
    using TrebleSends = std::array<double, regions>;
    void prepare(double rate, int channels) noexcept;
    void reset() noexcept;
    void trackBass(const double* sustained, const double* attack, const double* hz, int count,
                   double dt, double speed, int ticks) noexcept;
    struct Generated { double bass, treble; };
    Generated generate(double input, int ch, double bassSend, const TrebleSends&) noexcept;

private:
    using Complex = std::complex<double>;
    struct Band
    {
        Complex pole {};
        double feed = 0.0;
        void tune(double hz, double width, double rate) noexcept;
    };
    struct Partial
    {
        Complex first {}, value {}, previous {};
        Complex push(double x, const Band&) noexcept;
        double frequency(double rate) const noexcept;
    };
    struct Candidate { double hz = 0.0, support = 0.0; int harmonic = 2; };
    static Candidate findPair(const double* power, const double* hz, int count) noexcept;
    struct UpperBand { Band band; double second = 0.0, third = 0.0; int region = 0, lag = 1; };
    struct Coherence
    {
        std::array<Complex, 16> history {};
        Complex cross {};
        double currentPower = 0.0, delayedPower = 0.0;
        Ramp trust;
        void observe(Complex, int index, int lag, double follow, int ticks) noexcept;
    };
    struct StereoBand
    {
        double midPower = 0.0, power = 0.0, gain = 1.0;
        Ramp even;
    };
    struct State
    {
        std::array<Partial, 3> bass {};
        std::array<Partial, 7> upper {};
        std::array<Complex, 7> upperOutput {};
        std::array<Coherence, 7> coherence {};
        std::array<Ramp, 3> lineCeiling;
        std::array<double, 7> energy {}, peakPower {};
        std::array<double, 2> bassHigh {}, bassLow {}, guard1 {}, guard2 {}, upperHigh {};
        double inputPeak = 0.0, previous = 0.0, damage = 0.0;
        double pitchError = 1.0;
        int flat = 0, countdown = 0, historyIndex = 0;
        Ramp confidence;
    };
    std::array<State, 2> states {};
    std::array<Band, 3> bassBands {};
    std::array<UpperBand, 7> upperBands {};
    std::array<StereoBand, 7> stereoBands {};
    BiquadCoefficients bassHigh {}, bassLow {}, guard1 {}, guard2 {}, upperHigh {};
    double rate = 48000.0, trackedHz = 0.0, support = 0.0, age = 0.0, lowBed = 0.0;
    double energyFollow = 0.0, spectralDecay = 0.0, peakDecay = 0.0, damageDecay = 0.0;
    double coherenceFollow = 0.0;
    int harmonic = 2, coherenceInterval = 1, channels = 0;
};
}
