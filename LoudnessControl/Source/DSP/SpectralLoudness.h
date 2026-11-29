#pragma once

#include "DspSupport.h"
#include "DspTuning.h"
#include <complex>
#include <vector>

namespace loudness::dsp
{
// Relative timbre and L/R loudness cue. A causal analysis sidechain. The
// waveform, calibrated broadband LUFS meters and the silence gate stay separate.
class SpectralLoudness
{
public:
    void prepare(double rate, int channels, int hop, const std::array<BiquadCoefficients, 2>&);
    void reset() noexcept;
    void interrupt() noexcept;
    double observe(const std::vector<AudioPoint>& samples, int detectorChannels) noexcept;
    double observe(const std::vector<AudioPoint>& samples) noexcept { return observe(samples, channels); }

private:
    using Complex = std::complex<double>;
    using Bands = std::array<std::array<double, 2>, tuning::auditoryBands>;
    struct Bin { int band; double upper, weight; };

    void analyse() noexcept;
    std::vector<Complex> ring, fft, twiddle;
    std::vector<double> window;
    std::vector<int> reversed;
    std::vector<Bin> bins;
    std::array<double, 257> binauralDb {};
    Bands envelope {};
    int size = 0, write = 0, filled = 0, countdown = 0, interval = 1, channels = 0;
    double attack = 1.0, release = 1.0, follow = 1.0, reference = 0.0, referenceMass = 0.0, offset = 0.0;
    bool validEnvelope = false;
};
}
