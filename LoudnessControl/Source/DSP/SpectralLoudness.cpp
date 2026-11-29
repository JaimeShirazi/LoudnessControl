#include "SpectralLoudness.h"
#include "PerformanceTrace.h"

namespace loudness::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
double erbNumber(double hz) noexcept { return 21.4 * std::log10(1.0 + 0.00437 * hz); }

// A power doubling exponent in sones, followed by the inhibited summation in
// Moore et al. (2016), Eq. 6. Evaluate only during prepare. The table expresses
// the binaural increment at FIXED summed energy relative to a one-sided band.
double binauralIncrement(double weakFraction)
{
    if (weakFraction == 0.0) return 0.0;
    constexpr double exponent = 0.3010299956639812; // twice the loudness per 10 dB
    const double a = std::pow(weakFraction, exponent);
    const double b = std::pow(1.0 - weakFraction, exponent);
    const auto inhibited = [](double own, double other)
    {
        return 0.5 * own * (1.0 + std::pow(1.0 / std::cosh(other / own), 1.598));
    };
    return (10.0 / exponent) * std::log10(inhibited(a, b) + inhibited(b, a));
}
}

void SpectralLoudness::prepare(double rate, int channelCount, int hop,
                               const std::array<BiquadCoefficients, 2>& filters)
{
    channels = channelCount;
    const int order = std::clamp(static_cast<int>(std::lround(std::log2(rate * tuning::spectrumSeconds))), 5, 13);
    size = 1 << order;
    interval = std::max(1, static_cast<int>(std::lround(tuning::spectrumUpdateSeconds * rate / hop)));
    const double dt = interval * hop / rate;
    attack = -std::expm1(-dt / tuning::spectralAttackSeconds);
    release = -std::expm1(-dt / tuning::spectralReleaseSeconds);
    follow = -std::expm1(-dt / tuning::spectralReferenceSeconds);
    ring.resize(size); fft.resize(size); window.resize(size); reversed.resize(size);
    twiddle.resize(size / 2); bins.resize(size / 2 + 1);
    for (int i = 0; i < size; ++i)
    {
        window[i] = 0.5 - 0.5 * std::cos(2.0 * pi * i / size);
        reversed[i] = i == 0 ? 0 : (reversed[i >> 1] >> 1) | ((i & 1) << (order - 1));
        if (i < size / 2) twiddle[i] = std::polar(1.0, -2.0 * pi * i / size);
    }
    const double maxErb = erbNumber(std::min(16000.0, rate * 0.5));
    for (int k = 0; k <= size / 2; ++k)
    {
        const auto z = std::polar(1.0, -2.0 * pi * k / size);
        double weight = (k == 0 || k == size / 2) ? 0.5 : 1.0;
        for (const auto& c : filters)
            weight *= std::norm((c.b0 + c.b1*z + c.b2*z*z) / (1.0 + c.a1*z + c.a2*z*z));
        const double position = std::clamp(erbNumber(k * rate / size) / maxErb * (tuning::auditoryBands-1),
                                           0.0, static_cast<double>(tuning::auditoryBands-1));
        const int band = std::min(tuning::auditoryBands-2, static_cast<int>(position));
        bins[k] = { band, position-band, weight };
    }
    for (std::size_t i = 0; i < binauralDb.size(); ++i)
        binauralDb[i] = binauralIncrement(0.5 * i / (binauralDb.size()-1));
    reset();
}

void SpectralLoudness::interrupt() noexcept
{
    // Require a full new contiguous window; old or excluded samples never
    // enter the first FFT after a gap. Keep the programme reference on short gaps.
    filled = countdown = 0;
    validEnvelope = false;
}

void SpectralLoudness::reset() noexcept
{
    interrupt();
    referenceMass = 0.0;
    write = 0;
    reference = offset = 0.0;
}

double SpectralLoudness::observe(const std::vector<AudioPoint>& audio, int detectorChannels) noexcept
{
    channels = detectorChannels;
    for (const auto& s : audio)
    {
        ring[write] = { s.audio[0], s.audio[1] };
        write = (write + 1) & (size - 1);
    }
    filled = std::min(size, filled + static_cast<int>(audio.size()));
    if (filled == size && --countdown <= 0)
    {
        analyse();
        countdown = interval;
    }
    return offset;
}

void SpectralLoudness::analyse() noexcept
{
   #if LOUDNESS_PROFILE
    profile::Stage stage { &profile::Callback::fftUs };
   #endif
    // Pack the two real channels in one transform. Bit reversal, Hann weights,
    // twiddles and the bin-to-band map were all computed off the audio thread.
    for (int i = 0; i < size; ++i)
        fft[reversed[i]] = ring[(write + i) & (size - 1)] * window[i];
    for (int width = 2; width <= size; width *= 2)
    {
        const int half = width / 2, stride = size / width;
        for (int start = 0; start < size; start += width)
            for (int j = 0; j < half; ++j)
            {
                const auto even = fft[start + j];
                const auto odd = fft[start + j + half] * twiddle[j * stride];
                fft[start + j] = even + odd;
                fft[start + j + half] = even - odd;
            }
    }

    Bands power {};
    double total = 0.0;
    for (int k = 0; k <= size / 2; ++k)
    {
        const auto& bin = bins[k];
        const auto a = fft[k], b = std::conj(fft[(size-k) & (size-1)]);
        const double energies[2] = { std::norm(a+b), std::norm(a-b) };
        for (int c = 0; c < channels; ++c)
        {
            const double energy = energies[c] * bin.weight;
            power[bin.band][c] += (1.0-bin.upper)*energy;
            power[bin.band+1][c] += bin.upper*energy;
            total += energy;
        }
    }
    if (total <= 0.0) return;

    double sum = 0.0, specific = 0.0, binaural = 0.0;
    for (int i = 0; i < tuning::auditoryBands; ++i)
    {
        auto& e = envelope[i];
        for (int c = 0; c < channels; ++c)
        {
            const double fraction = power[i][c] / total;
            const double coefficient = fraction > e[c] ? attack : release;
            e[c] = validEnvelope ? e[c] + coefficient * (fraction - e[c]) : fraction;
        }
        const double both = e[0] + (channels == 2 ? e[1] : 0.0);
        sum += both;
        specific += std::sqrt(both);
        if (channels == 2 && both > 0.0)
        {
            const double position = 2.0 * (binauralDb.size()-1) * std::min(e[0],e[1]) / both;
            const int k = std::min(static_cast<int>(position), static_cast<int>(binauralDb.size())-2);
            binaural += both * (binauralDb[k] + (position-k)*(binauralDb[k+1]-binauralDb[k]));
        }
    }
    validEnvelope = true;
    const double shape = tuning::spectralWeight * 10.0 * std::log10(specific*specific / sum)
                       + tuning::binauralWeight * binaural / sum;
    // Normalise the amount of evidence. One mixed onset spectrum must not
    // acquire a full 1.5 seconds' weight when the reference is first seeded.
    referenceMass += follow*(1.0-referenceMass);
    reference += (follow/referenceMass)*(shape-reference);
    const double delta = shape - reference;
    offset = std::copysign(std::clamp(std::abs(delta)-tuning::spectralDeadbandDb,
                                      0.0, tuning::spectralLimitDb), delta);
}
}
