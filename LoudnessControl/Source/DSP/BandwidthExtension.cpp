#include "BandwidthExtension.h"

namespace loudness::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;

BiquadCoefficients section(double hz, double rate, double q, bool highPass) noexcept
{
    const double k = std::tan(pi * std::min(0.45, hz / rate));
    const double a = 1.0 / (1.0 + k / q + k*k);
    const double b = highPass ? a : k*k*a;
    return { b, highPass ? -2.0*b : 2.0*b, b, 2.0*(k*k-1.0)*a, (1.0-k/q+k*k)*a };
}
}

void BandwidthExtension::prepare(double rate) noexcept
{
    constexpr double butterworthQ = 0.7071067811865475;
    bodyHigh = section(180.0, rate, butterworthQ, true);
    bodyLow  = section(1000.0, rate, butterworthQ, false);
    bassHigh = section(52.0, rate, butterworthQ, true);
    bassLow  = section(185.0, rate, butterworthQ, false);
    // Two receiving octaves allow a low-pass near 2 kHz and one near 5 kHz
    // to select different donors. Only the parallel excitation is band-limited.
    for (int i = 0; i < 2; ++i)
    {
        auto& f = treble[i];
        const double top = std::min(i == 0 ? 2800.0 : 6200.0, 0.14 * rate);
        const double lower = i == 0 ? 2200.0 : 5550.0;
        f.available = 2.0*top > lower && lower < 0.40*rate;
        f.donorHigh = section(i == 0 ? 750.0 : 2000.0, rate, butterworthQ, true);
        // Fourth-order Butterworth before the quadratic leaves room for sum products.
        f.donorLow1 = section(top, rate, 0.541196100146197, false);
        f.donorLow2 = section(top, rate, 1.306562964876377, false);
        f.receiveHigh = section(lower, rate, butterworthQ, true);
        f.receiveLow = section(std::min(i == 0 ? 5700.0 : 14200.0, 0.42*rate), rate, butterworthQ, false);
    }
    decay = std::exp(-1.0 / (rate * 0.075));
    reset();
}

double BandwidthExtension::generate(double input, int ch, double lowSend, const std::array<double, 2>& trebleSends) noexcept
{
    auto& s = states[ch];
    double added = 0.0;
    if (lowSend > 0.0)
    {
        const double x = filterSample(filterSample(input, bodyHigh, s.bodyHigh), bodyLow, s.bodyLow);
        s.bodyPeak = std::max(std::abs(x), decay * s.bodyPeak);
        // Adjacent voiced harmonics produce their spacing as a difference tone.
        // A single sinusoid makes DC and its second harmonic, no invented suboctave.
        const double pairs = x * x / std::max(1.0e-12, s.bodyPeak);
        added = lowSend * filterSample(filterSample(pairs, bassHigh, s.bassHigh), bassLow, s.bassLow);
    }
    for (int i = 0; i < 2; ++i)
    {
        const auto& f = treble[i];
        if (trebleSends[i] <= 0.0 || !f.available) continue;
        auto& band = s.treble[i];
        const double x = filterSample(filterSample(filterSample(input, f.donorHigh, band.donorHigh),
                                      f.donorLow1, band.donorLow1), f.donorLow2, band.donorLow2);
        band.peak = std::max({ std::abs(x), std::abs(band.previous), decay * band.peak });
        // Average x^2 over the linear segment between samples (first-order ADAA).
        // The divided difference for this polynomial is defined even on equal samples.
        const double excitation = (x*x + x*band.previous + band.previous*band.previous)
                                / (3.0 * std::max(1.0e-12, band.peak));
        band.previous = x;
        added += trebleSends[i] * filterSample(filterSample(excitation, f.receiveHigh, band.receiveHigh),
                                               f.receiveLow, band.receiveLow);
    }
    return added;
}
}
