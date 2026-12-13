#pragma once

#include "DspVersion.h"
#include "SpectralLoudness.h"
#include "SpectralBalance.h"
#include "SpatialBalance.h"
#include "DspTuning.h"
#include "PerformanceTrace.h"
#include "../Parameters.h"
#include <cstdint>
#include <vector>

namespace loudness::dsp
{
class LoudnessLeveller
{
public:
    void setSpectrumQueue(SpectrumQueue* queue, std::uint32_t stream) noexcept { balance.setSpectrumQueue(queue, stream); }
    void setImagingQueue(ImagingQueue* queue, std::uint32_t stream) noexcept { spatial.setImagingQueue(queue, stream); }
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    void setSpectralDiagnostics(SpectralBalance::Diagnostics d) noexcept { balance.setDiagnostics(d); }
#endif
    void prepare(double rate, int channels, int hopSamples);
    void reset() noexcept;
    void setParameters(const parameters::Values&, bool initialise, DspVersion, bool captureHistory) noexcept;
    void setPregain(float db, int samples) noexcept { pregain.set(fromDb(db), samples); }
    float getPregainDb() const noexcept { return static_cast<float>(20.0 * std::log10(pregain.getCurrent())); }
    void setDetectorChannels(int externalChannels, bool initialise) noexcept;
    AudioPoint push(const Stereo&, const Stereo& key = {}) noexcept;
    void playbackStarted() noexcept;
    const KWeighting::Coefficients& weighting() const noexcept { return coefficients; }
    int latency() const noexcept { return (tuning::previewHops + 3) * hop; }

private:
    using Coefficients = BiquadCoefficients;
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
        double target, cutSpeed, liftSpeed, down, up, threshold, silence, independence;
        double gate; // Silence amount, 0..1.
        double gainFor(double level) const noexcept;
        double quietGain(double level, double& blend) const noexcept;
    };
    struct Evidence
    {
        double power = 0.0, levelDb = 0.0, peak = 0.0, cyclePower = 0.0, cycleTrust = 0.0;
        double anchorDb = 0.0, regularDb = 0.0, silenceMix = 0.0;
        bool excluded = false;
    };
    struct GainMemory
    {
        double power = 0.0, correctionDb = 0.0, silenceDb = 0.0, guardPower = 0.0, silenceMix = 0.0;
        int quietHops = 0, activeHops = 0;
        bool valid = false;
    };
    struct Hop
    {
        std::vector<AudioPoint> signal;  // selected detector, plus limiter automation
        std::vector<Stereo> programme;   // the spectrally processed main bus, in source order
        Curve curve {};
        double blendTrimDb = 0.0, regularTrimDb = 0.0;
        std::array<Evidence, 3> levels {}; // summed detector, left, right
        std::array<double, 2> channelPower {};
        int detectorChannels = 0;
        bool restart = false, reroute = false;
    };

    // The causal history can grow independently of lookahead and host latency.
    static constexpr int slots = tuning::pastHops + tuning::previewHops + 4;
    Hop& at(std::int64_t n) noexcept { return timeline[static_cast<std::size_t>(n % slots)]; }
    double localPower(std::int64_t centre, int lane, int past, int preview, bool useGate) noexcept;
    double stabilisedPower(const Evidence&, double local) const noexcept;
    void finishPending() noexcept;
    void finishHop() noexcept;
    double onsetGainBound(std::int64_t n, int lane, double timbreDb) noexcept;
    double guardGainBound(std::int64_t n, int lane, double freshPower, double timbreDb) noexcept;
    void estimate(std::int64_t centre, int lane) noexcept;
    void render(std::int64_t n) noexcept;
    double balanceSpeed() const noexcept;

    SpectralLoudness spectral;
    SpectralBalance balance;
    SpatialBalance spatial;
    parameters::Values balanceParameters {};
    bool balanceDirty = true;
    bool captureBalanceHistory = false;
    bool adaptiveBalance = false;
    double cutShare = 0.5, compressionMask = 0.0, balanceContextFollow = 0.0;
    std::vector<SpectralBalance::Weighted> programmeK;
    int pendingStart = 0;
    std::array<Coefficients, 2> coefficients {};
    std::array<CycleAverage, 2> cycles {};
    KWeighting adjustedMeter, keyMeter;
    std::array<Hop, slots> timeline;
    std::vector<AudioPoint> ready;
    Ramp pregain, ceiling, limiterSpeed, target, cutSpeed, liftSpeed, downward, upward, threshold, silence;
    double rate = 0.0, hopSeconds = 0.0, edgeRatio = 1.0, floorPower = 0.0;
    std::array<GainMemory, 3> memory {};
    double onsetHops = 1.0;
    struct GainPath
    {
        std::array<double, 2> boundaryDb {}, lastApplied {}, transition {};
    };
    GainPath fullPath, regularPath;
    double cycleAgreement = 1.0, guardDecay = 0.0;
    int shortestCycle = 0, longestCycle = 0;
    double commandedCeiling = 1.0;
    int keyChannels = 0, transitionLeft = 0;
    int channels = 0, hop = 0, pos = 0, automationSamples = 1, automationHops = 1;
    int staleHops = 1, acquisitionHops = 1;
    Ramp silenceAmount;
    bool limiterOn = true;
    std::int64_t index = 0;
};
}
