#pragma once

#include "SpectralLoudness.h"
#include "DspTuning.h"
#include "HistoryQueue.h"
#include "../Parameters.h"
#include <cstdint>
#include <vector>

namespace loudness::dsp
{
class LoudnessLeveller
{
public:
    void prepare(double rate, int channels, int hopSamples);
    void reset() noexcept;
    void setParameters(const parameters::Values&, bool initialise) noexcept;
    void setDetectorChannels(int externalChannels, bool initialise) noexcept;
    AudioPoint push(const Stereo&, HistorySample& marker, const Stereo& key = {}) noexcept;
    void playbackStarted() noexcept { at(index).restart = true; }
    int latency() const noexcept { return (tuning::previewHops + 3) * hop; }

private:
    using Coefficients = BiquadCoefficients;
    struct Biquad
    {
        double z1 = 0.0, z2 = 0.0;
        double apply(double x, const Coefficients&) noexcept;
    };
    struct Meter
    {
        std::array<Biquad, 2> shelf {}, highPass {};
        double weighted(double x, int channel, const std::array<Coefficients, 2>&) noexcept;
        double power(const Stereo&, int channels, const std::array<Coefficients, 2>&) noexcept;
    };
    struct CycleAverage
    {
        std::vector<double> delay;
        double mismatch = 0.0, reference = 0.0;
        int write = 0, compared = 0;
        double lastSample = 0.0, sum = 0.0, power = 0.0;
        int length = 0, lastLength = 0;
        bool started = false, regular = false;
        void reset() noexcept;
        void observe(double sample, double square, int shortest, int longest, double agreement) noexcept;
    };
    struct Curve
    {
        double target, speed, down, up, threshold;
        bool gate;
        double gainFor(double level) const noexcept;
    };
    struct Hop
    {
        std::vector<AudioPoint> signal;  // selected detector, plus limiter automation
        std::vector<Stereo> programme;   // the trimmed main bus, in source-sample order
        Curve curve {};
        double input = 0.0, adjusted = 0.0, anchorDb = 0.0;
        std::array<double, 2> channelPower {}, programmePower {};
        int detectorChannels = 0;
        double evidence = 0.0, levelDb = 0.0, peak = 0.0, cyclePower = 0.0, cycleTrust = 0.0;
        bool hasSignal = false, excluded = false, restart = false, reroute = false;
    };

    // The causal history can grow independently of lookahead and host latency.
    static constexpr int slots = tuning::pastHops + tuning::previewHops + 4;
    Hop& at(std::int64_t n) noexcept { return timeline[static_cast<std::size_t>(n % slots)]; }
    double localPower(std::int64_t centre, int past, int preview, bool useGate) noexcept;
    double stabilisedPower(const Hop&, double local) const noexcept;
    void finishHop() noexcept;
    double onsetGainBound(std::int64_t n, double timbreDb) noexcept;
    void estimate(std::int64_t centre) noexcept;
    void render(std::int64_t n) noexcept;

    SpectralLoudness spectral;
    HistorySample readyFrame {};
    std::array<Coefficients, 2> coefficients {};
    std::array<CycleAverage, 2> cycles {};
    Meter inputMeter, adjustedMeter, correctedMeter, keyMeter;
    std::array<Hop, slots> timeline;
    std::vector<AudioPoint> ready;
    std::array<std::array<double, 3>, tuning::meterHops> meterHistory {};
    std::array<bool, tuning::meterHops> meterHasProgramme {};
    Ramp pregain, ceiling, limiterSpeed, target, speed, downward, upward, threshold;
    double rate = 0.0, hopSeconds = 0.0, edgeRatio = 1.0, floorPower = 0.0;
    double memoryPower = 0.0, correctionDb = 0.0, nextDisplay = 0.0;
    double onsetHops = 1.0;
    double boundaryDb = 0.0, cycleAgreement = 1.0;
    int shortestCycle = 0, longestCycle = 0;
    double commandedCeiling = 1.0;
    double lastAppliedGain = 1.0, transitionGain = 1.0;
    int keyChannels = 0, transitionLeft = 0;
    int channels = 0, hop = 0, pos = 0, automationSamples = 1, automationHops = 1;
    int staleHops = 1, acquisitionHops = 1, quietHops = 0, activeHops = 0;
    bool memoryValid = false, gate = true, limiterOn = true, lastExcluded = false;
    std::int64_t index = 0;
};
}
