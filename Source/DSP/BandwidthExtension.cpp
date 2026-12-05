#include "BandwidthExtension.h"

namespace loudness::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double floorPower = 1.0e-24;

double unit(double x) noexcept { return std::clamp(x, 0.0, 1.0); }

BiquadCoefficients section(double hz, double rate, double q, bool highPass) noexcept
{
    const double k = std::tan(pi * std::min(0.45, hz / rate));
    const double a = 1.0 / (1.0 + k / q + k*k);
    const double b = highPass ? a : k*k*a;
    return { b, highPass ? -2.0*b : 2.0*b, b, 2.0*(k*k-1.0)*a, (1.0-k/q+k*k)*a };
}
}

void BandwidthExtension::Band::tune(double hz, double width, double sampleRate) noexcept
{
    const double angle = 2.0*pi*hz/sampleRate;
    feed = -std::expm1(-width*angle);
    pole = std::polar(1.0-feed, angle);
}

BandwidthExtension::Complex BandwidthExtension::Partial::push(double x, const Band& band) noexcept
{
    // Cascaded positive-frequency resonators. Twice the input compensates the
    // half-amplitude positive-frequency component of a real sinusoid.
    previous = value;
    first = band.pole*first + (2.0*band.feed)*x;
    value = band.pole*value + band.feed*first;
    return value;
}

double BandwidthExtension::Partial::frequency(double sampleRate) const noexcept
{
    const auto step = value*std::conj(previous);
    return std::atan2(step.imag(), step.real()) * (sampleRate/(2.0*pi));
}

void BandwidthExtension::Coherence::observe(Complex sample, int index, int lag, double follow, int ticks) noexcept
{
    const auto delayed = history[(index+16-lag)&15];
    history[index] = sample;
    cross += follow*(sample*std::conj(delayed)-cross);
    currentPower += follow*(std::norm(sample)-currentPower);
    delayedPower += follow*(std::norm(delayed)-delayedPower);
    const double correlated = std::norm(cross)/(currentPower*delayedPower+floorPower*floorPower);
    trust.set(unit((correlated-0.07)/0.58), ticks);
}

void BandwidthExtension::prepare(double sampleRate, int channelCount) noexcept
{
    rate = sampleRate;
    channels = channelCount;
    bassHigh = section(25.0, rate, 0.7071, true);
    bassLow = section(240.0, rate, 0.7071, false);
    // Reject remote high-frequency donors before transposition. Taper each
    // harmonic separately as its passband approaches Nyquist.
    guard1 = section(0.155*rate, rate, 0.5411961, false);
    guard2 = section(0.155*rate, rate, 1.3065630, false);
    upperHigh = section(950.0, rate, 0.7071, true);
    coherenceInterval = std::max(1, static_cast<int>(std::lround(0.00075*rate)));
    coherenceFollow = -std::expm1(-coherenceInterval/(rate*0.026));
    constexpr double centres[] { 720, 1100, 1650, 2500, 3700, 5400, 7800 };
    for (int i = 0; i < static_cast<int>(upperBands.size()); ++i)
    {
        const double hz = centres[i];
        auto& b = upperBands[i];
        b.region = i < 2 ? 0 : i < 4 ? 1 : 2;
        b.second = unit((0.45 - 2.0*hz/rate)/0.15);
        b.third = unit((0.45 - 3.0*hz/rate)/0.15);
        b.lag = std::clamp(static_cast<int>(std::lround(8.0*rate/(hz*coherenceInterval))), 1, 15);
        b.band.tune(hz, 0.23, rate);
    }
    energyFollow = -std::expm1(-1.0/(rate*0.018));
    spectralDecay = std::exp(-1.0/(rate*0.024));
    peakDecay = std::exp(-1.0/(rate*0.006));
    damageDecay = std::exp(-1.0/(rate*0.022));
    reset();
}

void BandwidthExtension::reset() noexcept
{
    states = {};
    stereoBands = {};
    for (auto& band : stereoBands) band.even.set(1.0, 1, true);
    trackedHz = support = age = lowBed = 0.0;
    harmonic = 2;
}

BandwidthExtension::Candidate BandwidthExtension::findPair(const double* power, const double* hz, int count) noexcept
{
    // Interpolate local maxima of the existing sixth-octave analyser. Require
    // partials in the same frame, with compatible tuning and appreciable energy.
    struct Peak { double hz, power; };
    std::array<Peak, 20> peaks {};
    int n = 0;
    double total = floorPower;
    for (int j = 1; j+1 < count && hz[j] < 1150.0; ++j)
    {
        total += power[j];
        if (hz[j] < 63.0 || power[j] <= floorPower || power[j] <= power[j-1] || power[j] <= power[j+1]) continue;
        const double l = std::log(std::max(floorPower, power[j-1])/power[j]);
        const double r = std::log(std::max(floorPower, power[j+1])/power[j]);
        const double offset = 0.5*(l-r)/(l+r);
        if (n < static_cast<int>(peaks.size())) peaks[n++] = { hz[j]*std::exp2(offset/6.0), power[j] };
    }
    Candidate best;
    double top = 0.0, rival = 0.0;
    for (int i = 0; i < n; ++i)
        for (int h : {2, 3})
        {
            const double f = peaks[i].hz/h;
            if (f < 34.0 || f > 205.0) continue;
            for (int j = i+1; j < n; ++j)
            {
                const double other = peaks[j].hz/(2*h-1);
                if (other > 1.055*f) break;
                const double agreement = unit((0.055-std::abs(other/f-1.0))/0.035);
                const double weak = std::min(peaks[i].power, peaks[j].power);
                const double score = weak * agreement;
                if (score <= 0.0) continue;
                if (score > top)
                {
                    if (std::abs(f-best.hz) > 0.09*f) rival = std::max(rival, top);
                    top = score;
                    best = { 0.5*(f+other), agreement*unit(weak/(0.045*total)), h };
                }
                else if (std::abs(f-best.hz) > 0.09*f) rival = std::max(rival, score);
            }
        }
    best.support *= unit((1.1-rival/(top+floorPower))/0.68);
    return best;
}

void BandwidthExtension::trackBass(const double* sustained, const double* attack, const double* hz, int count,
                                   double dt, double speed, int ticks) noexcept
{
    double low = 0.0, total = floorPower;
    for (int i = 0; i < count; ++i)
    {
        total += attack[i];
        if (hz[i] < 600.0) low += attack[i];
    }
    const double onset = unit((low/(lowBed+floorPower)-1.3)/2.0)*unit((low/total-0.38)/0.42);
    lowBed += -std::expm1(-dt/0.055)*(low-lowBed);
    auto candidate = findPair(sustained, hz, count);
    bool percussion = false;
    // The wider, earlier analysis tap can support a short pitched kick. It
    // cannot interrupt an established bass note or trigger a free-running tail.
    if (onset > 0.15 && candidate.support < 0.40 && support < 0.25)
    {
        const auto early = findPair(attack, hz, count);
        if (early.support*onset > candidate.support)
        {
            candidate = early;
            candidate.support *= onset;
            percussion = true;
        }
    }
    const bool same = candidate.harmonic == harmonic && std::abs(candidate.hz-trackedHz) < 0.085*trackedHz;
    if (candidate.support > 0.0 && (same || support < 0.025))
    {
        if (!same)
        {
            age = 0.0;
            for (auto& s : states) { s.bass = {}; s.pitchError = 0.05; s.confidence.set(0.0, 1, true); }
        }
        trackedHz = same ? trackedHz + 0.45*(candidate.hz-trackedHz) : candidate.hz;
        harmonic = candidate.harmonic;
        age += dt;
        bassBands[0].tune(trackedHz, 0.12, rate);
        bassBands[1].tune(harmonic*trackedHz, 0.105, rate);
        bassBands[2].tune((2*harmonic-1)*trackedHz, 0.105, rate);
    }
    else { candidate.support = 0.0; age = 0.0; }
    const double desired = candidate.support*unit(age/(percussion ? 0.008 : 0.021+0.018*(1.0-speed)));
    support += -std::expm1(-dt/(desired > support ? 0.010 : 0.006))*(desired-support);
    for (auto& s : states)
    {
        // Check instantaneous pitch of the actual local donors. A matching
        // pair in the stereo power sum alone cannot authorise a difference tone.
        const double a = s.bass[1].frequency(rate)/harmonic;
        const double b = s.bass[2].frequency(rate)/(2*harmonic-1);
        const double error = std::clamp((a-b)/std::max(1.0, trackedHz), -0.15, 0.15);
        s.pitchError += -std::expm1(-dt/0.009)*(error-s.pitchError);
        const double tuned = unit((0.026-std::abs(s.pitchError))/0.018);
        s.confidence.set(support*tuned*unit((0.09-std::abs(error))/0.05), ticks);
    }
}

BandwidthExtension::Generated BandwidthExtension::generate(double input, int ch, double bassSend, const TrebleSends& sends) noexcept
{
    auto& s = states[ch];
    s.inputPeak = std::max(std::abs(input), peakDecay*s.inputPeak);
    const double confidence = s.confidence.next();
    double bass = 0.0;
    if (trackedHz > 0.0)
    {
        const auto fundamental = s.bass[0].push(input, bassBands[0]);
        const auto a = s.bass[1].push(input, bassBands[1]);
        const auto b = s.bass[2].push(input, bassBands[2]);
        const double donor = std::max({std::norm(a), std::norm(b), floorPower});
        const double present = std::norm(fundamental);
        // 2*2-3 and 2*3-5 both recover f0. The cubic phase relation also
        // follows source polarity and interchannel delays. Bound by the weaker
        // donor and withdraw where an actual fundamental already dominates.
        const auto recovered = a*a*std::conj(b)/donor;
        const double lock = unit((present/donor-0.006)/0.050);
        bass = (1.0-lock)*recovered.real();
        if (lock > 0.0)
            bass += lock*fundamental.real()*std::sqrt(std::norm(recovered)/std::max(present, floorPower));
        bass *= donor/(donor+5.0*present);
    }
    bass = filterSample(filterSample(bass, bassHigh, s.bassHigh), bassLow, s.bassLow);
    bass = std::clamp(bass, -s.inputPeak, s.inputPeak)*bassSend*confidence;

    const bool plateau = std::abs(input) > 0.78*s.inputPeak && s.inputPeak > 1.0e-10
                      && std::abs(input-s.previous) < 0.00005*s.inputPeak;
    s.flat = plateau ? std::min(8, s.flat+1) : 0;
    s.damage = s.flat >= 2 ? 1.0 : damageDecay*s.damage;
    s.previous = input;
    const double guarded = filterSample(filterSample(input, guard1, s.guard1), guard2, s.guard2);
    const bool observe = s.countdown-- == 0;
    if (observe)
    {
        s.countdown = coherenceInterval-1;
        s.historyIndex = (s.historyIndex+1)&15;
    }
    double treble = 0.0;
    for (int i = 0; i < static_cast<int>(upperBands.size()); ++i)
    {
        const auto& b = upperBands[i];
        if (b.second == 0.0) continue;
        // A third analytic section rejects remote partials before multiplication.
        auto& z = s.upperOutput[i];
        auto& stereo = stereoBands[i];
        if (channels == 2 && ch == 0)
        {
            // Both stored partials still refer to the preceding sample.
            // Squaring a side-only donor makes it common to L and R. Fade
            // just the even order as this donor approaches a mono null.
            if (observe)
            {
                const auto right = states[1].upperOutput[i];
                stereo.midPower += coherenceFollow*(std::norm(z+right)-stereo.midPower);
                stereo.power += coherenceFollow*(std::norm(z)+std::norm(right)-stereo.power);
                const double fold = (stereo.midPower+floorPower)/(stereo.power+floorPower);
                stereo.even.set(unit((fold-0.025)/0.24), coherenceInterval);
            }
            stereo.gain = stereo.even.next();
        }
        z = b.band.pole*z + b.band.feed*s.upper[i].push(guarded, b.band);
        auto& coherence = s.coherence[i];
        if (observe) coherence.observe(z, s.historyIndex, b.lag, coherenceFollow, coherenceInterval);
        const double p = std::norm(z);
        s.energy[i] += energyFollow*(p-s.energy[i]);
        s.peakPower[i] = std::max(p, spectralDecay*s.peakPower[i]);
        const double norm = std::max({s.peakPower[i], s.energy[i], floorPower});
        const double transient = std::min(1.0, s.energy[i]/norm);
        const auto square = z*z;
        const double second = square.real()/std::sqrt(norm);
        const double third = (square*z).real()/norm;
        const double trust = coherence.trust.next();
        double send = sends[b.region];
        if (i < static_cast<int>(s.lineCeiling.size()))
        {
            // Limit exposed octave copies in the presence range. The nearest
            // upper resonator already measures the dry receiving partials.
            // Complex donors retain their broader reconstruction budget.
            auto& ceiling = s.lineCeiling[i];
            if (observe)
            {
                const double ratio = s.energy[i+2]/std::max(s.energy[i],floorPower);
                ceiling.set(0.035+0.80*std::sqrt(std::min(2.0,ratio)), coherenceInterval);
            }
            const double limit = ceiling.next();
            send -= trust*(i == 2 ? 0.60 : 1.0)*std::max(0.0,send-limit);
        }
        treble += send*(0.25+0.75*transient)*(0.22+0.78*trust) *
                  (stereo.gain*b.second*second + 0.32*b.third*third*(1.0-s.damage));
    }
    treble = filterSample(treble, upperHigh, s.upperHigh);
    return { bass, (1.0-0.78*s.damage)*treble };
}
}
