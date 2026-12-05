#pragma once

#include "DspSupport.h"
#include <complex>
#include <cstdint>

namespace loudness::dsp
{
// Feed dry programme once per source sample. A true return publishes a new
// frame. The optional attack hint can defer births but cannot create a pitch.
class HarmonicTracker
{
public:
    static constexpr int orders = 8, tracks = 2, alternatives = 8;
    enum class State { acquiring, continuing, releasing };
    enum class Verdict { supported, weak, nonPrimitive, sparse, owned };
    struct Partial
    {
        double hz = 0.0, ownership = 0.0;
        // Complex peak amplitude at Frame::phaseSample, before propagation.
        std::array<std::complex<double>, 2> amplitude {};
        int order = 0;
    };
    struct Track
    {
        std::uint32_t id = 0;
        State state = State::acquiring;
        double hz = 0.0, confidence = 0.0, octaveEvidence = 0.0, power = 0.0;
        int count = 0;
        std::array<Partial, orders> partials {};
    };
    struct Hypothesis
    {
        double hz = 0.0, score = 0.0;
        int partials = 0;
        Verdict verdict = Verdict::weak;
    };
    struct Frame
    {
        std::int64_t sample = 0; // publication sample, on the input clock
        double phaseSample = 0.0;
        std::array<Track, tracks> selected {};
        std::array<Hypothesis, alternatives> considered {};
        int count = 0;
    };

    void prepare(double rate, int channels) noexcept;
    void reset() noexcept;
    bool push(const Stereo&, double attackHint = 0.0) noexcept;
    const Frame& frame() const noexcept { return result; }

private:
    using Complex = std::complex<double>;
    static constexpr int capacity = 512, peakLimit = 40, tracked = 5, maxStages = 10;
    struct Peak
    {
        double hz = 0.0, level = 0.0, quality = 0.0;
        std::array<Complex, 2> amplitude {};
    };
    struct Fit
    {
        Hypothesis h;
        std::array<int, orders> peaks {};
        double energy = 0.0, confidence = 0.0, octave = 0.0;
    };
    struct History
    {
        Track track;
        int hits = 0, misses = 0;
    };

    void analyse(double attackHint) noexcept;
    void spectrum() noexcept;
    int findPeaks(std::array<Peak, peakLimit>&, double& strongest, double& broadband) noexcept;
    Fit fit(double hz, const std::array<Peak, peakLimit>&, int count,
            std::uint64_t owned, double strongest, double broadband) const noexcept;
    void follow(const std::array<Track, tracked>&, int count, bool attack) noexcept;
    void remember(const Hypothesis&) noexcept;

    std::array<std::array<HalfBandDecimator, maxStages>, 2> decimator {};
    std::array<Complex, capacity> ring {}, fft {}, rotation {};
    std::array<Complex, capacity/2> twiddle {};
    std::array<std::array<Complex, capacity/2>, 2> bins {}, previous {};
    std::array<double, capacity> window {};
    std::array<int, capacity> bitReverse {};
    std::array<double, capacity/2> power {};
    std::array<History, tracked> history {};
    Frame result;
    std::uint32_t nextId = 0;
    std::int64_t clock = 0;
    double analysisRate = 0.0, fastPower = 0.0, slowPower = 0.0, attack = 0.0;
    double fastFollow = 0.0, slowFollow = 0.0, attackDecay = 0.0;
    int channels = 0, stages = 0, stride = 1, size = capacity, hop = 1;
    int write = 0, filled = 0, countdown = 0;
    bool previousValid = false;
};
}
