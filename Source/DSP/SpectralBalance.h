#pragma once

#include "BandwidthExtension.h"
#include "DspTuning.h"
#include "SpectrumMeter.h"
#include "../Parameters.h"
#include <vector>
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
#include "HarmonicTracker.h"
#endif

namespace loudness::dsp
{
// The minimum-phase EQ shares the leveller's buffered input hop. Analysis
// alone is decimated. All spectral state is fixed, including the pitch history.
class SpectralBalance
{
public:
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    enum class Tap { output, bass, treble, generated, preEq, postEq, match, airSend, eq4k, eq11k, evidence11k };
    struct Diagnostics
    {
        double targetOverride = -1.0;
        Tap tap = Tap::output;
        void* context = nullptr;
        void (*emit)(void*, Stereo) noexcept = nullptr;
        void (*pitchFrame)(void*, const HarmonicTracker::Frame&) noexcept = nullptr;
        void (*pitchSample)(void*) noexcept = nullptr;
    };
    void setDiagnostics(Diagnostics d) noexcept
    {
        diagnostics = d;
        if (d.pitchFrame) harmonicTracker.prepare(1.0/sampleSeconds,channels);
    }
#endif
    using Weighted = std::array<double, 2>;
    void prepare(double rate, int channels, int hop, const std::array<BiquadCoefficients, 2>&);
    void reset() noexcept;
    void setSpectrumQueue(SpectrumQueue* queue, std::uint32_t stream) noexcept { spectrum.setQueue(queue, stream); }
    void setParameters(const parameters::Values&) noexcept;
    void setCompressionContext(bool adaptive, double timing, double masking) noexcept
    {
        adaptiveTiming = adaptive;
        compressorSpeed = timing;
        compressionMask = masking;
    }
    bool isActive() const noexcept
    {
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        if (diagnostics.emit || diagnostics.pitchFrame) return true;
#endif
        return running || spectrum.isActive();
    }
    void process(Stereo* programme, Weighted* weighted, int count, AudioPoint* historyPoints) noexcept;

private:
    struct SpectrumTaps { Stereo input {}, tonal {}; bool extension = false, tonalActive = false; };
    SpectrumMeter spectrum;
    std::vector<SpectrumTaps> spectrumTaps;
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    Diagnostics diagnostics;
    HarmonicTracker harmonicTracker;
#endif
    static constexpr int bandsPerOctave = 6, maxBands = 10 * bandsPerOctave + 1;
    static constexpr int peakSpacing = 3; // half-octave audio EQ
    static constexpr int maxDecimations = 13, maxPeaks = (maxBands + peakSpacing-1) / peakSpacing;
    using Bands = std::array<double, maxBands>;
    using PeakValues = std::array<double, maxPeaks>;
    struct Octave { int first = 0, count = 0; };
    struct Bandpass
    {
        double b0 = 0.0, a1 = 0.0, a2 = 0.0;
        double filter(double input, std::array<double, 2>& state) const noexcept;
    };
    struct Pitch
    {
        std::array<double, 256> ring {};
        int write = 0, filled = 0;
        void push(double sample) noexcept;
        double periodicity(int window, int firstLag, int lastLag) const noexcept;
    };
    struct Analysis
    {
        std::array<HalfBandDecimator, maxDecimations> tree {};
        std::array<std::array<std::array<double, 2>, 2>, maxBands> filters {};
        Pitch pitch;
        Bands power {}, attack {};
        double dry = 0.0, periodic = 0.0;
    };
    struct Profile
    {
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        double upperEvidence = 0.0;
#endif
        Bands noise {}, minimum {}, previousMinimum {}, shape {}, previousShare {}, evidenceTime {};
        PeakValues tonalDb {}, onsetDb {}, directDb {}, fluxPower {}, previousPower {}, opportunity {};
        PeakValues eqRequestDb {}, upperDetailDb {};
        PeakValues liftEvidence {};
        struct Change { double background = 0.0, anchor = 0.0, remaining = 0.0, acquire = 0.0; };
        std::array<Change, maxPeaks> changes {};
        std::array<double, 6> envelope {}; // local octave shares, including the body below the first donor
        double acquisition = 0.0;
        double recent = 0.0, mass = 0.0, quietTime = 0.0;
        double fastMid = 0.0, slowMid = 0.0, modulation = 0.0;
        double lowSend = 0.0, fluxDry = 0.0;
        BandwidthExtension::TrebleSends trebleSend {};
        bool started = false;
    };
    struct Peak
    {
        double bandState = 0.0, lowState = 0.0;
        Ramp damping, output;
    };
    struct Equaliser
    {
        std::array<Peak, maxPeaks> peaks {};
        std::array<std::array<double, 2>, 2> deltaK {}, matchK {};
        Ramp match, lowSend;
        std::array<Ramp, BandwidthExtension::regions> trebleSend;
    };
    struct Energy { double dry = 0.0, wet = 0.0; };
    struct Match { Energy fast, slow; double db = 0.0; };
    void prepareBands(double rate);
    void prepareEqualiser(double rate);
    void makeReferences(double rate);
    void collect(Analysis&, double sample) noexcept;
    void update() noexcept;
    void estimate(Profile&, const Bands&, const Bands& attack, double dry, double periodicity) noexcept;
    void smoothRequests(Profile&) const noexcept;
    void updateSends(Profile&, const Bands&, const Bands& reliable, double voice, double activity, double slow) noexcept;
    void configure(int firstChannel, int endChannel, const Profile& separate, double mix) noexcept;
    double requestedDb(const Profile&, int peak) const noexcept;
    void shape(Stereo&, Weighted&, double wet, double generated, SpectrumTaps*) noexcept;
    void render(Stereo*, Weighted*, int count, AudioPoint* historyPoints) noexcept;
    double matchLevel(Match&, Energy, double seconds) noexcept;
    double pooled(const Bands&, int centre) const noexcept;

    std::array<Analysis, 2> analysis {};
    std::array<Profile, 3> profiles {}; // linked, left, right
    std::array<Equaliser, 2> equalisers {};
    std::array<Match, 3> matches {}; // linked, left, right
    std::array<BiquadCoefficients, 2> kWeight {};
    Bands centreHz {}, speech {}, music {}, pooledSpeech {}, pooledMusic {}, meterFollow {}, bandDelay {};
    Bands attackFollow {}, attackSpeech {}, attackMusic {};
    std::array<Octave, maxDecimations + 1> octaves {};
    std::array<Bandpass, maxBands> bandpass {};
    PeakValues warp {}, upperBlend {};
    struct BellFit
    {
        PeakValues inverseQ {}, weight {};
        std::array<PeakValues, maxPeaks> overlap {}; // small-signal dB response per dB of bell gain
    };
    BellFit legacyBells, wideBells;
    BandwidthExtension extension;
    Ramp enable, generatorMix;
    double recentDryPeak = 0.0, crestAllowance = 1.0, crestMix = 1.0;
    int channels = 0, bands = 0, peaks = 0, deepest = 0;
    int interval = 1, fadeSamples = 1, position = 0, eqTail = 0;
    int pitchTap = 0, pitchWindow = 0, shortestLag = 0, longestLag = 0;
    int minAge = 0, minLength = 1, pitchAge = 0, pitchInterval = 1;
    double dt = 0.003, sampleSeconds = 0.0, amount = 0.0, independence = 0.0, speed = 0.5, gatePower = 0.0;
    double directWeight = 0.0;
    double compressorSpeed = 0.5, compressionMask = 0.0;
    bool adaptiveTiming = false;
    bool running = false, generatorWanted = true, generatorWasActive = false, separateReady = false;
};
}
