#pragma once

#include "BandwidthExtension.h"
#include "DspTuning.h"
#include "../Parameters.h"

namespace loudness::dsp
{
// Causal programme EQ. Analysis alone is decimated; the minimum-phase audio
// path stays at host rate. All storage is fixed, including the pitch history.
class SpectralBalance
{
public:
    void prepare(double rate, int channels, const std::array<BiquadCoefficients, 2>&);
    void reset() noexcept;
    void setParameters(const parameters::Values&) noexcept;
    bool isActive() const noexcept { return running; }
    void process(Stereo& programme, std::array<double, 2>& weighted) noexcept;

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
        Bands power {}, matchPower {};
        double dry = 0.0, wet = 0.0, matchInput = 0.0, periodic = 0.0;
    };
    struct Profile
    {
        Bands noise {}, minimum {}, previousMinimum {}, shape {}, previousShare {}, evidenceTime {};
        PeakValues tonalDb {}, onsetDb {}, fluxPower {};
        double recent = 0.0, mass = 0.0, quietTime = 0.0, presence = 0.0;
        double fastMid = 0.0, slowMid = 0.0, modulation = 0.0;
        double lowSend = 0.0, fluxDry = 0.0, matchDry = 0.0, matchWet = 0.0, residualDb = 0.0;
        std::array<double, 2> trebleSend {};
        bool started = false;
    };
    struct Peak
    {
        double bandState = 0.0, lowState = 0.0;
        double damping = 0.0, output = 0.0, dampingStep = 0.0, outputStep = 0.0;
    };
    struct Equaliser
    {
        std::array<Peak, maxPeaks> peaks {};
        std::array<std::array<double, 2>, 2> deltaK {};
        Ramp prediction, residual, lowSend;
        std::array<Ramp, 2> trebleSend;
    };
    struct Energy { double dry = 0.0, wet = 0.0; };
    void prepareBands(double rate);
    void prepareEqualiser(double rate);
    void makeReferences(double rate);
    void collect(Analysis&, double sample) noexcept;
    void update() noexcept;
    void estimate(Profile&, const Bands&, double dry, double wet, double periodicity) noexcept;
    Energy configure(int channel, const Profile& linked, const Profile& separate, double mix) noexcept;
    double pooled(const Bands&, int centre) const noexcept;

    std::array<Analysis, 2> analysis {};
    std::array<Profile, 3> profiles {}; // linked, left, right
    std::array<Equaliser, 2> equalisers {};
    std::array<BiquadCoefficients, 2> kWeight {};
    Bands centreHz {}, speech {}, music {}, pooledSpeech {}, pooledMusic {}, meterFollow {}, bandDelay {};
    std::array<Octave, maxDecimations + 1> octaves {};
    std::array<Bandpass, maxBands> bandpass {};
    PeakValues warp {}, inverseQ {}, peakWeight {};
    std::array<PeakValues, maxBands> overlap {}; // small-signal dB response per dB of bell gain
    BandwidthExtension extension;
    Ramp enable, generatorMix;
    int channels = 0, bands = 0, peaks = 0, deepest = 0;
    int interval = 1, fadeSamples = 1, position = 0;
    int pitchTap = 0, pitchWindow = 0, shortestLag = 0, longestLag = 0;
    int minAge = 0, minLength = 1, pitchAge = 0, pitchInterval = 1;
    double dt = 0.004, amount = 0.0, independence = 0.0, speed = 0.5, gatePower = 0.0;
    bool running = false, generatorWanted = true, generatorWasActive = false;
};
}
