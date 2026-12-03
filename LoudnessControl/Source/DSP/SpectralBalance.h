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
    static constexpr int maxSplits = 13;
    using Bands = std::array<double, maxSplits + 1>;
    struct Split
    {
        std::array<double, 16> delay {};
        int write = 0;
        bool push(double x, double& low, double& high) noexcept;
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
        std::array<Split, maxSplits> tree {};
        Pitch pitch;
        Bands power {};
        double dry = 0.0, wet = 0.0;
    };
    struct Profile
    {
        Bands shortPower {}, noise {}, minimum {}, previousMinimum {}, shape {}, gainDb {};
        double recent = 0.0, mass = 0.0, quietTime = 0.0, presence = 0.0;
        double fastMid = 0.0, slowMid = 0.0, modulation = 0.0;
        double lowSend = 0.0, matchDry = 0.0, matchWet = 0.0, matchDb = 0.0;
        std::array<double, 2> trebleSend {};
        bool started = false;
    };
    struct Shelf
    {
        double bandState = 0.0, lowState = 0.0;
        Ramp pole, damping, bandMix, lowMix;
    };
    struct Equaliser
    {
        std::array<Shelf, maxSplits> shelves {};
        std::array<std::array<double, 2>, 2> deltaK {};
        Ramp base, match, lowSend;
        std::array<Ramp, 2> trebleSend;
    };
    void makeReferences(double rate);
    void collect(Analysis&, double sample) noexcept;
    void update() noexcept;
    void estimate(Profile&, const Bands&, double dry, double wet, double periodicity) noexcept;
    void configure(int channel, const Profile& linked, const Profile& separate, double mix) noexcept;

    std::array<Analysis, 2> analysis {};
    std::array<Profile, 3> profiles {}; // linked, left, right
    std::array<Equaliser, 2> equalisers {};
    std::array<BiquadCoefficients, 2> kWeight {};
    Bands centreHz {}, warp {}, speech {}, music {}, powerScale {};
    BandwidthExtension extension;
    Ramp enable, generatorMix;
    int channels = 0, splits = 0, interval = 1, fadeSamples = 1, position = 0;
    int pitchTap = 0, pitchWindow = 0, shortestLag = 0, longestLag = 0;
    int minAge = 0, minLength = 1;
    double dt = 0.02, amount = 0.0, independence = 0.0, speed = 0.5, gatePower = 0.0;
    bool running = false, generatorWanted = true, generatorWasActive = false;
};
}
