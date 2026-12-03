#include "SpectralBalance.h"
#include <complex>

namespace loudness::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double tiny = 1.0e-24;
// Symmetric 15-tap Kaiser-windowed half-band FIR. The centre tap is 1/2,
// alternating taps vanish and the off-centre taps sum to 1/2 at DC.
constexpr std::array<double, 4> halfBand { -0.00067568, 0.01270625, -0.06267969, 0.30064912 };

double alpha(double dt, double seconds) noexcept { return -std::expm1(-dt / seconds); }
double powerDb(double power) noexcept { return 10.0 * std::log10(std::max(tiny, power)); }
double smooth(double x) noexcept
{
    x = std::clamp(x, 0.0, 1.0);
    return x*x*(3.0 - 2.0*x);
}
double blend(double a, double b, double t) noexcept { return (1.0 - t)*a + t*b; }

// Spectral density, dB relative to 1 kHz. P.50 Table 1 (male artificial
// voice) supplies the speech anchors; the guard bands beyond 100..8000 Hz
// are design choices. Interpolate on log frequency, then integrate in Hz.
double speechDensity(double hz) noexcept
{
    constexpr std::array<double, 10> f { 45, 100, 200, 400, 800, 1600, 3150, 6300, 8000, 16000 };
    constexpr std::array<double, 10> d { -16, 5.8, 10.8, 9.6, 2.9, -6.1, -14.7, -20.0, -20.6, -37 };
    if (hz <= f.front()) return d.front() + 16.0*std::log2(hz / f.front());
    for (std::size_t i = 1; i < f.size(); ++i)
        if (hz <= f[i]) return blend(d[i-1], d[i], std::log(hz/f[i-1]) / std::log(f[i]/f[i-1]));
    return d.back() - 18.0*std::log2(hz/f.back());
}

// Pestana et al., AES 135 (2013): approximately -5 dB/octave in the
// midrange, with steeper high-frequency decay and roll-off below the bass peak.
double musicDensity(double hz) noexcept
{
    const double mid = -5.0*std::log2(std::clamp(hz, 85.0, 4000.0) / 1000.0);
    return mid + 13.0*std::min(0.0, std::log2(hz/85.0))
               - 8.5*std::max(0.0, std::log2(hz/4000.0));
}
}

double SpectralBalance::Bandpass::filter(double input, std::array<double, 2>& state) const noexcept
{
    // The numerator is b0 * (1 - z^-2). Share its product between both taps.
    const double feed = b0*input;
    const double y = feed + state[0];
    state[0] = state[1] - a1*y;
    state[1] = -feed - a2*y;
    return y;
}

bool SpectralBalance::Split::push(double& x) noexcept
{
    const int newest = write;
    delay[newest] = x;
    write = (write + 1) & 15;
    if (write & 1) return false;
    double sides = 0.0;
    for (int i = 0; i < 4; ++i)
        sides += halfBand[i] * (delay[(newest + 16 - 2*i) & 15] + delay[(newest + 2 + 2*i) & 15]);
    x = 0.5 * delay[(newest + 9) & 15] + sides;
    return true;
}

void SpectralBalance::Pitch::push(double x) noexcept
{
    ring[write] = x;
    write = (write + 1) & 255;
    filled = std::min(256, filled + 1);
}

double SpectralBalance::Pitch::periodicity(int window, int firstLag, int lastLag) const noexcept
{
    if (filled < window + lastLag) return 0.0;
    double recent = 0.0, best = 0.0;
    for (int n = 1; n <= window; ++n)
    {
        const double x = ring[(write + 256 - n) & 255];
        recent += x*x;
    }
    if (recent < tiny) return 0.0;
    for (int lag = firstLag; lag <= lastLag; ++lag)
    {
        double cross = 0.0, past = 0.0;
        for (int n = 1; n <= window; ++n)
        {
            const double y = ring[(write + 256 - n - lag) & 255];
            cross += ring[(write + 256 - n) & 255] * y;
            past += y*y;
        }
        if (cross > 0.0) best = std::max(best, cross*cross / (recent*past + tiny*tiny));
    }
    return smooth((best - 0.52) / 0.34);
}

void SpectralBalance::prepare(double rate, int channelCount, const std::array<BiquadCoefficients, 2>& coefficients)
{
    channels = channelCount;
    kWeight = coefficients;
    interval = std::max(1, static_cast<int>(std::lround(0.020 * rate)));
    fadeSamples = std::max(1, static_cast<int>(std::lround(tuning::automationSeconds * rate)));
    dt = interval / rate;
    minLength = std::max(2, static_cast<int>(std::lround(0.48 / dt)));
    prepareBands(rate);
    prepareEqualiser(rate);
    double pitchRate = rate;
    pitchTap = 0;
    while (pitchRate > 3200.0 && pitchTap < deepest) { ++pitchTap; pitchRate *= 0.5; }
    shortestLag = std::clamp(static_cast<int>(std::ceil(pitchRate/250.0)), 2, 85);
    longestLag = std::clamp(static_cast<int>(std::ceil(pitchRate/65.0)), shortestLag, 85);
    pitchWindow = std::min(256 - longestLag, std::max(8, static_cast<int>(std::lround(0.035 * pitchRate))));
    makeReferences(rate);
    if constexpr (tuning::enableBandwidthExtension) extension.prepare(rate);
    reset();
}

void SpectralBalance::prepareBands(double rate)
{
    octaves = {};
    bands = deepest = 0;
    const double top = std::min(20000.0, 0.45*rate);
    const double halfWidth = std::log(2.0) / (2.0*bandsPerOctave);
    for (; bands < maxBands; ++bands)
    {
        const double hz = 31.25 * std::exp2(static_cast<double>(bands)/bandsPerOctave);
        if (hz > top) break;
        centreHz[bands] = hz;
        double localRate = rate;
        int level = 0;
        // At a decimated tap the centre stays below a quarter of its sample
        // rate, inside the preceding half-band filter's flat passband.
        while (level < maxDecimations && hz <= 0.125*localRate) { ++level; localRate *= 0.5; }
        deepest = std::max(deepest, level);
        auto& octave = octaves[level];
        if (octave.count == 0) octave.first = bands;
        ++octave.count;
        const double w = 2.0*pi*hz/localRate;
        // Two identical constant-peak bandpasses. Their combined power is
        // half at approximately half a band spacing on either side.
        const double width = std::sin(w) * std::sinh(halfWidth*w/std::sin(w))
                           / std::sqrt(std::sqrt(2.0) - 1.0);
        const double norm = 1.0 / (1.0 + width);
        bandpass[bands] = { width*norm, -2.0*std::cos(w)*norm, (1.0-width)*norm };
    }
}

void SpectralBalance::prepareEqualiser(double rate)
{
    // Third-octave control points, including the final analysis band. Slightly
    // wider bells keep broad moves smooth between points. Measure their actual
    // digital overlap so that neighbouring bells can also fit a local move.
    peaks = (bands + 2) / 2;
    for (int j = 0; j < peaks; ++j)
    {
        const double omega = 2.0*pi*centreHz[std::min(2*j, bands-1)]/rate;
        warp[j] = std::tan(0.5*omega);
        inverseQ[j] = 0.32 * omega/std::sin(omega);
    }
    for (int i = 0; i < peaks; ++i)
        for (int j = 0; j < peaks; ++j)
        {
            // Small-signal dB response per dB of bell gain, evaluated at i.
            const double u = warp[i]/warp[j];
            const double detune = (u - 1.0/u)/inverseQ[j];
            coupling[i][j] = 1.0/(1.0 + detune*detune);
        }
    // Factor once. At run time only forward/back substitution is needed.
    for (int k = 0; k < peaks; ++k)
        for (int i = k+1; i < peaks; ++i)
        {
            coupling[i][k] /= coupling[k][k];
            for (int j = k+1; j < peaks; ++j) coupling[i][j] -= coupling[i][k]*coupling[k][j];
        }
}

void SpectralBalance::makeReferences(double rate)
{
    speech = {}; music = {};
    // Pass each density through the same K-weighting and analysis filters as
    // the samples. Account for actual bandwidth, filter overlap and sample rate.
    constexpr int steps = 1200;
    const double ratio = std::pow((rate * 0.5)/8.0, 1.0/steps);
    const double stepCentre = std::sqrt(ratio);
    double totalSpeech = 0.0, totalMusic = 0.0, edge = 8.0;
    for (int k = 0; k < steps; ++k, edge *= ratio)
    {
        const double hz = edge * stepCentre;
        double omega = 2.0*pi*hz/rate;
        auto z = std::polar(1.0, -omega);
        double weight = edge * (ratio-1.0);
        for (const auto& c : kWeight)
            weight *= std::norm((c.b0 + c.b1*z + c.b2*z*z) / (1.0 + c.a1*z + c.a2*z*z));
        const double voice = std::pow(10.0, 0.1*speechDensity(hz));
        const double song = std::pow(10.0, 0.1*musicDensity(hz));
        for (int level = 0; level <= deepest; ++level)
        {
            const auto octave = octaves[level];
            const auto zz = z*z;
            for (int j = octave.first; j < octave.first + octave.count; ++j)
            {
                const auto& c = bandpass[j];
                const double power = std::norm(c.b0*(1.0-zz) / (1.0 + c.a1*z + c.a2*zz));
                const double band = weight * power*power;
                speech[j] += voice * band; music[j] += song * band;
                totalSpeech += voice * band; totalMusic += song * band;
            }
            double pass = 0.5;
            for (int i = 0; i < 4; ++i) pass += 2.0*halfBand[i]*std::cos((7-2*i)*omega);
            weight *= pass*pass;
            omega *= 2.0;
            z = zz;
        }
    }
    for (int j = 0; j < bands; ++j) { speech[j] /= totalSpeech; music[j] /= totalMusic; }
}

void SpectralBalance::reset() noexcept
{
    analysis = {}; profiles = {}; equalisers = {};
    for (auto& state : profiles)
    {
        state.minimum.fill(std::numeric_limits<double>::infinity());
        state.previousMinimum = state.minimum;
    }
    for (auto& eq : equalisers)
    {
        eq.match.set(1.0, 1, true);
        for (int j = 0; j < peaks; ++j)
        {
            const double g = warp[j];
            eq.peaks[j].damping = 1.0/(1.0 + g*(inverseQ[j]+g));
        }
    }
    if constexpr (tuning::enableBandwidthExtension) extension.reset();
    generatorWasActive = false;
    enable.set(0.0, 1, true);
    running = false;
    minAge = position = 0;
}

void SpectralBalance::setParameters(const parameters::Values& p) noexcept
{
    amount = std::clamp(p.spectralIndependence * 0.01, 0.0, 1.0);
    independence = std::clamp(p.stereoIndependence * 0.01, 0.0, 1.0);
    speed = std::clamp(p.spectralSpeed() * 0.01, 0.0, 1.0);
    if constexpr (tuning::enableBandwidthExtension)
    {
        generatorWanted = p.bandwidthExtension;
        generatorMix.set(generatorWanted ? 1.0 : 0.0, fadeSamples, !running);
    }
    if (amount > 0.0) running = true;
    if (!running) return;
    // With the gate disabled, use a conservative target-relative floor for learning EQ.
    const double threshold = p.silenceEnabled ? std::min(p.silence, p.target) : std::max(-95.0, p.target - 52.0);
    gatePower = std::pow(10.0, (threshold + 0.691) / 10.0);
    enable.set(amount > 0.0 ? 1.0 : 0.0, fadeSamples);
}

void SpectralBalance::collect(Analysis& a, double x) noexcept
{
    for (int level = 0; level <= deepest; ++level)
    {
        ++a.samples[level];
        const auto octave = octaves[level];
        for (int j = octave.first; j < octave.first + octave.count; ++j)
        {
            auto& state = a.filters[j];
            const auto& c = bandpass[j];
            const double y = c.filter(c.filter(x, state[0]), state[1]);
            a.power[j] += y*y;
        }
        if constexpr (tuning::enableBandwidthExtension)
            if (generatorWanted && level == pitchTap) a.pitch.push(x);
        if (level == deepest || !a.tree[level].push(x)) break;
    }
}

void SpectralBalance::process(Stereo& programme, std::array<double, 2>& weighted) noexcept
{
    const double wet = enable.next();
    if (amount == 0.0 && wet == 0.0) { reset(); return; }
    const double generated = tuning::enableBandwidthExtension ? generatorMix.next() : 0.0;
    if constexpr (tuning::enableBandwidthExtension)
    {
        if (generatorWasActive && generated == 0.0)
        {
            extension.reset();
            for (auto& a : analysis) a.pitch = {};
            // A later enable must learn sends from the current material.
            for (auto& profile : profiles) { profile.lowSend = 0.0; profile.trebleSend = {}; }
            for (auto& eq : equalisers)
            {
                eq.lowSend.set(0.0, 1, true);
                for (auto& send : eq.trebleSend) send.set(0.0, 1, true);
            }
        }
        generatorWasActive = generated > 0.0;
    }
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& a = analysis[ch];
        auto& eq = equalisers[ch];
        const double input = programme[ch], dryK = weighted[ch];
        collect(a, dryK);
        double x = input;
        for (int j = 0; j < peaks; ++j)
        {
            auto& peak = eq.peaks[j];
            const double g = warp[j];
            peak.damping += peak.dampingStep;
            peak.output += peak.outputStep;
            const double drive = peak.bandState + g*(x - peak.lowState);
            const double band = peak.damping * drive;
            const double low = peak.lowState + g*band;
            peak.bandState = 2.0*band - peak.bandState;
            peak.lowState = 2.0*low - peak.lowState;
            x += peak.output * drive;
        }
        if constexpr (tuning::enableBandwidthExtension)
            if (generated > 0.0)
                x += generated*extension.generate(input, ch, eq.lowSend.next(), { eq.trebleSend[0].next(), eq.trebleSend[1].next() });
        const double delta = wet * (x - input);
        const double shapedK = dryK + filterSample(filterSample(delta, kWeight[0], eq.deltaK[0]), kWeight[1], eq.deltaK[1]);
        a.dry += dryK * dryK; a.wet += shapedK * shapedK;
        const double match = blend(1.0, eq.match.next(), wet);
        programme[ch] = finiteFloat((input + delta) * match);
        // The same slow level-match ramp is included in the broadband detector.
        weighted[ch] = shapedK * match;
    }
    if (++position == interval) { update(); position = 0; }
}

void SpectralBalance::update() noexcept
{
    Bands sum {};
    double dry = 0.0, wet = 0.0, weightedPeriod = 0.0;
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& a = analysis[ch];
        double periodic = 0.0;
        if constexpr (tuning::enableBandwidthExtension)
            if (generatorWanted && a.dry / interval > gatePower * 0.1) periodic = a.pitch.periodicity(pitchWindow, shortestLag, longestLag);
        for (int level = 0; level <= deepest; ++level)
        {
            const auto octave = octaves[level];
            const double scale = 1.0/std::max(1, a.samples[level]);
            for (int j = octave.first; j < octave.first + octave.count; ++j)
            {
                a.power[j] *= scale;
                sum[j] += a.power[j];
            }
        }
        dry += a.dry; wet += a.wet; weightedPeriod += a.dry * periodic;
        if (channels == 2)
        {
            // Compare independent energy with the same stereo-referred threshold.
            Bands stereoPower {};
            for (int j = 0; j < bands; ++j) stereoPower[j] = 2.0*a.power[j];
            estimate(profiles[ch+1], stereoPower, 2.0*a.dry/interval, 2.0*a.wet/interval, periodic);
        }
        a.samples = {}; a.power = {}; a.dry = a.wet = 0.0;
    }
    estimate(profiles[0], sum, dry/interval, wet/interval, weightedPeriod/std::max(tiny, dry));
    for (int ch = 0; ch < channels; ++ch)
        configure(ch, profiles[0], profiles[ch+1], channels == 2 ? independence : 0.0);
    if (++minAge == minLength) minAge = 0;
}

void SpectralBalance::estimate(Profile& p, const Bands& measured, double dry, double wet, double periodic) noexcept
{
    p.recent = std::max(dry, p.recent*std::exp(-dt/2.0));
    const double floor = std::max(gatePower, p.recent * 0.0016);
    const double activity = smooth((powerDb(dry / std::max(tiny, floor)) - 0.5) / 7.0);
    p.quietTime = activity < 0.1 ? std::min(10.0, p.quietTime + dt) : 0.0;
    // An inter-syllable dip is a poor noise sample. Hold the EQ through short
    // gaps; the sends remain gated by current activity.
    const bool gap = p.quietTime >= 0.12;
    p.presence = std::max(activity, p.presence * (gap ? std::exp(-dt/0.075) : 1.0));
    Bands clean {}, reliable {};
    double mid = 0.0;
    const double shortFollow = alpha(dt, 0.055), noiseFall = alpha(dt, 0.14), noiseRise = alpha(dt, 4.0);
    for (int j = 0; j < bands; ++j)
    {
        auto& v = p.shortPower[j];
        v += shortFollow * (measured[j] - v);
        p.minimum[j] = std::min(p.minimum[j], v);
        const double minimum = std::min(p.minimum[j], p.previousMinimum[j]);
        // Learn the actual room spectrum in gaps. During foreground, slowly
        // track local minima with a floor budget, protecting sustained instruments.
        const double candidate = gap ? std::min(measured[j], floor) : std::min(minimum, gatePower * music[j]);
        const double follow = gap || candidate < p.noise[j] ? noiseFall : noiseRise;
        p.noise[j] += follow * (candidate - p.noise[j]);
        clean[j] = std::max(0.0, v - p.noise[j]);

        if (centreHz[j] >= 250.0 && centreHz[j] <= 2500.0) mid += measured[j];
        if (minAge + 1 == minLength)
        {
            p.previousMinimum[j] = p.minimum[j];
            p.minimum[j] = std::numeric_limits<double>::infinity();
        }
    }
    // Midband envelope modulation favours speech without keying the reference
    // to the treble roll-off that the EQ is trying to correct (Scheirer & Slaney).
    const double midDb = powerDb(std::max(mid, floor * 0.03));
    if (!p.started) { p.fastMid = p.slowMid = midDb; p.started = true; }
    p.fastMid += alpha(dt, 0.032) * (midDb - p.fastMid);
    p.slowMid += alpha(dt, 0.13) * (midDb - p.slowMid);
    p.modulation += alpha(dt, 0.65) * (std::abs(p.fastMid - p.slowMid) - p.modulation);
    const double voice = 0.15 + 0.75 * smooth((p.modulation - 1.1) / 3.5);

    const double slow = (1.0-speed)*(1.0-speed);
    const double learning = activity * alpha(dt, 0.16 + 1.64*slow);
    if (p.quietTime > 1.0) p.mass *= std::exp(-dt/0.45);
    p.mass += learning * (1.0 - p.mass);
    double total = 0.0;
    for (int j = 0; j < bands; ++j)
    {
        // Average powers before normalising: quiet consonants and loud vowels
        // then contribute in proportion to their energy in a long-term spectrum.
        p.shape[j] += learning/std::max(tiny, p.mass) * (clean[j] - p.shape[j]);
        total += p.shape[j];
        reliable[j] = smooth(powerDb(1.0 + p.shape[j]/(p.noise[j] + tiny)) / 8.0);
    }
    Bands error {};
    double bassDonor = 0.0;
    std::array<double, 2> trebleDonor {};
    std::array<double, 3> receiveTarget {}, receivePower {};
    for (int j = 0; j < bands; ++j)
    {
        const double share = p.shape[j] / std::max(tiny, total);
        const double wanted = blend(music[j], speech[j], voice);
        const double ratio = wanted / std::max(tiny, share);
        const double db = powerDb(ratio);
        const double hz = centreHz[j];
        // A full-mix reference can mistake an instrument's upper harmonics for excess.
        // Allow more natural variation on the cut side, especially for music.
        const double presence = smooth((hz-1000.0)/2200.0) * (1.0-0.65*voice);
        const double tolerance = db < 0.0 ? 0.9 + 4.5*presence : 0.9;
        const double residual = std::copysign(std::max(0.0, std::abs(db) - tolerance), db);
        // Allow correction in a weak but credible band. Keep boosts off a measured noise floor.
        const double credibility = residual > 0.0 ? reliable[j] : 1.0;
        const double edge = std::min(smooth((hz-32.0)/48.0), 1.0-smooth((hz-12000.0)/7000.0));
        error[j] = edge * credibility * std::clamp(residual, -12.0 + 8.0*presence, 16.0);
        if constexpr (tuning::enableBandwidthExtension)
        {
            if (!generatorWanted) continue;
            // Extension still responds to missing bandwidth. Pool energy in
            // each original receiving range so a single harmonic gap cannot
            // request the same send as a whole missing octave.
            int receiver = -1;
            if (hz >= 70.0 && hz <= 190.0) receiver = 0;
            if (hz >= 2550.0 && hz < 5550.0) receiver = 1;
            if (hz >= 5550.0 && hz <= 14000.0) receiver = 2;
            if (receiver >= 0)
            {
                receiveTarget[receiver] += wanted;
                receivePower[receiver] += share * fromDb(2.0*std::max(0.0, error[j]));
            }
            if (hz >= 190.0 && hz <= 1050.0) bassDonor += share * reliable[j];
            if (hz >= 650.0 && hz <= 3100.0) trebleDonor[0] += share * reliable[j];
            if (hz >= 1550.0 && hz <= 6400.0) trebleDonor[1] += share * reliable[j];
        }
    }
    const double confidence = smooth(p.mass / 0.24);
    // Quiet spaces between notes must not accelerate a pending EQ move.
    const double shapeFollow = gap ? alpha(dt, 0.065) : activity*alpha(dt, 0.08 + 0.44*slow);
    for (int j = 0; j < bands; ++j)
    {
        const double local = 0.86*error[j] + 0.07*(error[std::max(0, j-1)] + error[std::min(bands-1, j+1)]);
        p.gainDb[j] += shapeFollow * (p.presence * confidence * amount * local - p.gainDb[j]);
    }
    if constexpr (tuning::enableBandwidthExtension)
    {
        const double send = generatorWanted ? activity * confidence * amount * amount : 0.0;
        const auto deficit = [&](int i)
        {
            return smooth((powerDb(receiveTarget[i]/std::max(tiny, receivePower[i])) - 3.0) / 12.0);
        };
        const double low = 0.60 * send * periodic * smooth(bassDonor / 0.18) * deficit(0);
        const auto followSend = [this](double& current, double destination)
        {
            current += alpha(dt, 0.055) * (destination - current);
            if (current < 1.0e-6) current = 0.0;
        };
        followSend(p.lowSend, low);
        for (int i = 0; i < 2; ++i)
            followSend(p.trebleSend[i], 0.55*send*smooth(trebleDonor[i]/0.075)*deficit(i+1));
    }
    // Ratio of actual K-weighted energies, including generation. Loud vowels
    // carry more weight here than quiet tails or a large ratio near a zero.
    const double followMatch = alpha(dt, 0.12);
    p.matchDry += followMatch*(dry - p.matchDry);
    p.matchWet += followMatch*(wet - p.matchWet);
    const double match = p.matchDry > tiny && p.matchWet > tiny
                       ? std::clamp(powerDb(p.matchDry/p.matchWet), -16.0, 16.0) : 0.0;
    p.matchDb += alpha(dt, 0.045) * (p.presence * match - p.matchDb);
}

void SpectralBalance::configure(int channel, const Profile& linked, const Profile& separate, double mix) noexcept
{
    auto& eq = equalisers[channel];
    PeakValues gains {};
    for (int i = 0; i < peaks; ++i)
    {
        const int j = std::min(2*i, bands-1);
        const auto target = [&](const Profile& p)
        {
            return 0.5*p.gainDb[j] + 0.25*(p.gainDb[std::max(0, j-1)] + p.gainDb[std::min(bands-1, j+1)]);
        };
        gains[i] = blend(target(linked), target(separate), mix);
        for (int k = 0; k < i; ++k) gains[i] -= coupling[i][k]*gains[k];
    }
    for (int i = peaks-1; i >= 0; --i)
    {
        for (int k = i+1; k < peaks; ++k) gains[i] -= coupling[i][k]*gains[k];
        gains[i] /= coupling[i][i];
        const double a = fromDb(0.5*std::clamp(gains[i], -18.0, 18.0));
        const double g = warp[i], k = inverseQ[i]/a;
        const double damping = 1.0/(1.0 + g*(k+g));
        const double output = damping * inverseQ[i] * (a - 1.0/a);
        // Both normalised coefficients interpolate on the same clock. The
        // pole and zero pairs retain positive damping throughout the ramp.
        auto& peak = eq.peaks[i];
        peak.dampingStep = (damping - peak.damping)/interval;
        peak.outputStep = (output - peak.output)/interval;
    }
    eq.match.set(fromDb(blend(linked.matchDb, separate.matchDb, mix)), interval);
    if constexpr (tuning::enableBandwidthExtension)
    {
        eq.lowSend.set(blend(linked.lowSend, separate.lowSend, mix), interval);
        for (int i = 0; i < 2; ++i)
            eq.trebleSend[i].set(blend(linked.trebleSend[i], separate.trebleSend[i], mix), interval);
    }
}
}
