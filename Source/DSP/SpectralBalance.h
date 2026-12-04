#pragma once

#include "BandwidthExtension.h"
#include "DspTuning.h"
#include "../Parameters.h"

namespace loudness::dsp
{
// The minimum-phase EQ shares the leveller's buffered input hop. Analysis
// alone is decimated. All spectral state is fixed, including the pitch history.
class SpectralBalance
{
public:
    using Weighted = std::array<double, 2>;
    void prepare(double rate, int channels, int hop, const std::array<BiquadCoefficients, 2>&);
    void reset() noexcept;
    void setParameters(const parameters::Values&) noexcept;
    bool isActive() const noexcept { return running; }
    void process(Stereo* programme, Weighted* weighted, int count) noexcept;

private:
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
    struct Split
    {
        std::array<double, 16> delay {};
        int write = 0;
        bool push(double& sample) noexcept;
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
        std::array<Split, maxDecimations> tree {};
        std::array<std::array<std::array<double, 2>, 2>, maxBands> filters {};
        Pitch pitch;
        Bands power {}, attack {};
        double dry = 0.0, periodic = 0.0;
    };
    struct Profile
    {
        Bands noise {}, minimum {}, previousMinimum {}, shape {}, previousShare {}, evidenceTime {};
        PeakValues tonalDb {}, onsetDb {}, fluxPower {}, previousPower {}, opportunity {};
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
    void updateSends(Profile&, const Bands&, const Bands& reliable, double voice, double activity, double slow) noexcept;
    void configure(int channel, const Profile& linked, const Profile& separate, double mix) noexcept;
    void shape(Stereo&, Weighted&, double wet, double generated) noexcept;
    void render(Stereo*, Weighted*, int count) noexcept;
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
    PeakValues warp {}, inverseQ {}, peakWeight {};
    std::array<PeakValues, maxPeaks> overlap {}; // small-signal dB response per dB of bell gain
    BandwidthExtension extension;
    Ramp enable, generatorMix;
    int channels = 0, bands = 0, peaks = 0, deepest = 0;
    int interval = 1, fadeSamples = 1, position = 0, eqTail = 0;
    int pitchTap = 0, pitchWindow = 0, shortestLag = 0, longestLag = 0;
    int minAge = 0, minLength = 1, pitchAge = 0, pitchInterval = 1;
    double dt = 0.003, sampleSeconds = 0.0, amount = 0.0, independence = 0.0, speed = 0.5, gatePower = 0.0;
    bool running = false, generatorWanted = true, generatorWasActive = false;
};
}
