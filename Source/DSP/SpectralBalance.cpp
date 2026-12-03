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
    interval = std::max(1, static_cast<int>(std::lround(0.004 * rate)));
    fadeSamples = std::max(1, static_cast<int>(std::lround(tuning::automationSeconds * rate)));
    dt = interval / rate;
    minLength = std::max(2, static_cast<int>(std::lround(0.48 / dt)));
    pitchInterval = std::max(1, static_cast<int>(std::lround(0.020 / dt)));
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
        // Integrate at the tap's own clock. Some bass taps deliver no sample
        // in a control hop; their last energy estimate is still valid.
        meterFollow[bands] = alpha(1.0/localRate, std::max(0.0025, 1.25/hz));
        // Group delay at the centre: two bandpasses plus the cascaded FIR taps.
        bandDelay[bands] = 2.0/(width*localRate) + 7.0*(1.0/localRate - 1.0/rate);
    }
}

void SpectralBalance::prepareEqualiser(double rate)
{
    // Positive, overlapping half-octave contributions. A flat request shares
    // the gain between neighbours; a local request cannot force opposite-sign
    // bells on either side just to hit an interpolation point.
    peaks = (bands + peakSpacing-1) / peakSpacing;
    for (int j = 0; j < peaks; ++j)
    {
        const double omega = 2.0*pi*centreHz[peakSpacing*j]/rate;
        warp[j] = std::tan(0.5*omega);
        inverseQ[j] = 0.50 * omega/std::sin(omega);
    }
    for (int i = 0; i < bands; ++i)
        for (int j = 0; j < peaks; ++j)
        {
            const double u = std::tan(pi*centreHz[i]/rate)/warp[j];
            const double detune = (u - 1.0/u)/inverseQ[j];
            overlap[i][j] = 1.0/(1.0 + detune*detune);
        }
    for (int i = 0; i < peaks; ++i)
    {
        double sum = 0.0;
        for (int j = 0; j < peaks; ++j) sum += overlap[peakSpacing*i][j];
        peakWeight[i] = 1.0/sum;
    }
}

double SpectralBalance::pooled(const Bands& values, int centre) const noexcept
{
    // Triangular, one octave from end to end. Pool energies before taking
    // ratios so a trough between two harmonics cannot demand an isolated lift.
    double sum = 0.0;
    for (int d = -3; d <= 3; ++d)
        sum += (4-std::abs(d))*values[std::clamp(centre+d, 0, bands-1)];
    return sum/16.0;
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
    for (int j = 0; j < bands; ++j) { pooledSpeech[j] = pooled(speech, j); pooledMusic[j] = pooled(music, j); }
}

void SpectralBalance::reset() noexcept
{
    analysis = {}; profiles = {}; equalisers = {};
    for (auto& state : profiles)
    {
        state.minimum.fill(std::numeric_limits<double>::infinity());
        state.previousMinimum = state.minimum;
        state.shape = state.previousShare = music;
    }
    for (auto& eq : equalisers)
    {
        eq.prediction.set(1.0, 1, true);
        eq.residual.set(1.0, 1, true);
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
    minAge = pitchAge = position = 0;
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
        const auto octave = octaves[level];
        for (int j = octave.first; j < octave.first + octave.count; ++j)
        {
            auto& state = a.filters[j];
            const auto& c = bandpass[j];
            const double y = c.filter(c.filter(x, state[0]), state[1]);
            a.power[j] += meterFollow[j]*(y*y - a.power[j]);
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
            for (auto& a : analysis) { a.pitch = {}; a.periodic = 0.0; }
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
        const double prediction = blend(1.0, eq.prediction.next(), wet);
        const double residual = blend(1.0, eq.residual.next(), wet);
        programme[ch] = finiteFloat((input + wet*(x - input)) * prediction * residual);
        // Weight the actual output including generation and both moving gains.
        const double delta = programme[ch] - input;
        weighted[ch] = dryK + filterSample(filterSample(delta, kWeight[0], eq.deltaK[0]), kWeight[1], eq.deltaK[1]);
        const double predictedK = weighted[ch]/residual;
        a.dry += dryK*dryK; a.wet += predictedK*predictedK;
    }
    if (++position == interval) { update(); position = 0; }
}

void SpectralBalance::update() noexcept
{
    Bands sum {};
    double dry = 0.0, wet = 0.0, weightedPeriod = 0.0;
    const double follow = alpha(dt, 0.012);
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& a = analysis[ch];
        if constexpr (tuning::enableBandwidthExtension)
            if (pitchAge == 0) a.periodic = generatorWanted && a.dry/interval > gatePower*0.1
                                         ? a.pitch.periodicity(pitchWindow, shortestLag, longestLag) : 0.0;
        a.matchInput += follow*(a.dry/interval - a.matchInput);
        for (int j = 0; j < bands; ++j)
        {
            sum[j] += a.power[j];
            a.matchPower[j] += follow*(a.power[j] - a.matchPower[j]);
        }
        dry += a.dry; wet += a.wet; weightedPeriod += a.dry * a.periodic;
        if (channels == 2)
        {
            // Compare independent energy with the same stereo-referred threshold.
            Bands stereoPower {};
            for (int j = 0; j < bands; ++j) stereoPower[j] = 2.0*a.power[j];
            estimate(profiles[ch+1], stereoPower, 2.0*a.dry/interval, 2.0*a.wet/interval, a.periodic);
        }
        a.dry = a.wet = 0.0;
    }
    estimate(profiles[0], sum, dry/interval, wet/interval, weightedPeriod/std::max(tiny, dry));
    std::array<Energy, 2> energies {};
    Energy linked {};
    const double mix = channels == 2 ? independence : 0.0;
    for (int ch = 0; ch < channels; ++ch)
    {
        energies[ch] = configure(ch, profiles[0], profiles[ch+1], mix);
        linked.dry += energies[ch].dry;
        linked.wet += energies[ch].wet;
    }
    const auto match = [](Energy e)
    {
        return std::clamp(powerDb((e.dry + tiny)/(e.wet + tiny)), -16.0, 16.0);
    };
    const double linkedDb = match(linked);
    for (int ch = 0; ch < channels; ++ch)
        equalisers[ch].prediction.set(fromDb(blend(linkedDb, match(energies[ch]), mix)), interval);
    if (++minAge == minLength) minAge = 0;
    if (++pitchAge == pitchInterval) pitchAge = 0;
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
    Bands fast {}, reliable {};
    double mid = 0.0, total = 0.0;
    const double noiseFall = alpha(dt, 0.14), noiseRise = alpha(dt, 4.0);
    for (int j = 0; j < bands; ++j)
    {
        const double v = measured[j];
        p.minimum[j] = std::min(p.minimum[j], v);
        const double minimum = std::min(p.minimum[j], p.previousMinimum[j]);
        // Learn the actual room spectrum in gaps. During foreground, slowly
        // track local minima with a floor budget, protecting sustained instruments.
        const double candidate = gap ? std::min(measured[j], floor) : std::min(minimum, gatePower * music[j]);
        const double follow = gap || candidate < p.noise[j] ? noiseFall : noiseRise;
        p.noise[j] += follow * (candidate - p.noise[j]);
        fast[j] = std::max(0.0, v - p.noise[j]);
        total += fast[j];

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
    const double learning = alpha(dt, 0.15 + 1.5*slow);
    const double confirmedLearning = alpha(dt, 0.020 + 0.48*slow);
    if (gap) p.mass *= std::exp(-dt/0.09);
    p.mass += activity * alpha(dt, 0.030 + 0.15*slow) * (1.0 - p.mass);
    const double confidence = smooth(p.mass);
    double shapeTotal = 0.0;
    for (int j = 0; j < bands; ++j)
    {
        reliable[j] = smooth(powerDb(1.0 + fast[j]/(p.noise[j] + tiny)) / 8.0);
        fast[j] /= std::max(tiny, total);
        const double previous = p.previousShare[j], now = fast[j], baseline = p.shape[j];
        p.previousShare[j] = now;
        // Learn normalised observations, giving each active hop a bounded vote.
        // Only the part of a change supported by two successive hops can enter
        // memory. Require persistence before opening up the upward outlier cap.
        const double held = std::clamp(baseline, std::min(previous, now), std::max(previous, now));
        const double seed = 0.015 * music[j] + tiny;
        const int direction = held > 1.8*baseline + seed && now >= 0.80*previous ? 1
                            : held + seed < 0.55*baseline && now <= 1.25*previous ? -1 : 0;
        auto& age = p.evidenceTime[j];
        age = direction != 0 && activity > 0.25
            ? direction*std::min(0.25, std::max(0.0, direction*age) + dt) : 0.0;
        const double confirmed = smooth((std::abs(age) - std::max(0.008, bandDelay[j]))/0.024);
        const double bounded = std::min(held, blend(2.5*(baseline+seed), 1.0, confirmed));
        p.shape[j] += activity*blend(learning, confirmedLearning, confirmed)*(bounded-baseline);
        shapeTotal += p.shape[j];
    }
    for (int j = 0; j < bands; ++j) p.shape[j] /= std::max(tiny, shapeTotal);
    const double liftFollow = alpha(dt, 0.055 + 0.32*slow), cutFollow = alpha(dt, 0.018 + 0.23*slow);
    const double gapFollow = alpha(dt, 0.065);
    const double onsetAttack = alpha(dt, 0.004 + 0.035*slow), onsetRelease = alpha(dt, 0.016 + 0.024*slow);
    const double fluxFollow = alpha(dt, 0.075);
    const double levelRise = p.fluxDry > gatePower ? std::max(1.0, dry/p.fluxDry) : 1.0;
    p.fluxDry += fluxFollow*(dry-p.fluxDry);
    double bassDonor = 0.0;
    std::array<double, 2> trebleDonor {};
    std::array<double, 3> receiveTarget {}, receivePower {};
    for (int j = 0; j < bands; ++j)
    {
        const bool controlPoint = j % peakSpacing == 0;
        if (!controlPoint && !(tuning::enableBandwidthExtension && generatorWanted)) continue;
        const double tonal = pooled(p.shape, j), immediate = pooled(fast, j);
        const double reference = blend(pooledMusic[j], pooledSpeech[j], voice);
        const double tonalDb = powerDb(reference/std::max(tiny, tonal));
        const double hz = centreHz[j];
        // A full-mix reference can mistake an instrument's upper harmonics for excess.
        // Allow more natural variation on the cut side, especially for music.
        const double presence = smooth((hz-1000.0)/2200.0) * (1.0-0.65*voice);
        const double cutTolerance = 0.9 + 4.5*presence;
        const double credibility = pooled(reliable, j) * smooth(immediate/(0.025*reference + tiny));
        const double sustained = tonalDb > 0.0 ? credibility*std::max(0.0, tonalDb-0.9)
                                               : std::min(0.0, tonalDb+cutTolerance);
        const double edge = std::min(smooth((hz-32.0)/48.0), 1.0-smooth((hz-12000.0)/7000.0));
        const double error = edge * std::clamp(sustained, -12.0 + 8.0*presence, 16.0);
        if (controlPoint)
        {
            const int i = j/peakSpacing;
            const double target = amount*p.presence*confidence*error;
            const double follow = target > std::max(0.0, p.tonalDb[i]) ? liftFollow : cutFollow;
            p.tonalDb[i] += (gap ? gapFollow : activity*follow)*(target - p.tonalDb[i]);
            // Only excess foreground can override the current tonal gain.
            // The onset envelope releases even in a short gap when learning holds.
            const double novelty = smooth((immediate-tonal)/(tonal + 0.12*reference + tiny));
            // A level drop leaves long bass filters ringing. Demand an actual
            // local rise, discounting any rise shared with the entire input.
            const double power = immediate*total, expected = p.fluxPower[i]*levelRise;
            const double localRise = smooth((power-expected)/(expected + gatePower*reference + tiny));
            p.fluxPower[i] += fluxFollow*(power - p.fluxPower[i]);
            const double fastDb = powerDb(reference/std::max(tiny, immediate));
            const double cut = edge*std::clamp(fastDb+cutTolerance, -12.0 + 8.0*presence, 0.0);
            const double onset = activity*localRise*novelty*(0.25 + 0.75*speed)*std::min(0.0, amount*cut - p.tonalDb[i]);
            p.onsetDb[i] += (onset < p.onsetDb[i] ? onsetAttack : onsetRelease)*(onset - p.onsetDb[i]);
        }
        if constexpr (tuning::enableBandwidthExtension)
        {
            if (!generatorWanted) continue;
            const double share = p.shape[j];
            // Extension still responds to missing bandwidth. Pool energy in
            // each original receiving range so a single harmonic gap cannot
            // request the same send as a whole missing octave.
            int receiver = -1;
            if (hz >= 70.0 && hz <= 190.0) receiver = 0;
            if (hz >= 2550.0 && hz < 5550.0) receiver = 1;
            if (hz >= 5550.0 && hz <= 14000.0) receiver = 2;
            if (receiver >= 0)
            {
                const double wanted = blend(music[j], speech[j], voice);
                receiveTarget[receiver] += wanted;
                receivePower[receiver] += share * fromDb(2.0*std::max(0.0, error));
            }
            if (hz >= 190.0 && hz <= 1050.0) bassDonor += share * reliable[j];
            if (hz >= 650.0 && hz <= 3100.0) trebleDonor[0] += share * reliable[j];
            if (hz >= 1550.0 && hz <= 6400.0) trebleDonor[1] += share * reliable[j];
        }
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
    // The fast model already compensates the EQ. Measure only its residual
    // error (including the generator), on active material and with a bounded trim.
    const double followMatch = alpha(dt, 0.080);
    p.matchDry += followMatch*(dry - p.matchDry);
    p.matchWet += followMatch*(wet - p.matchWet);
    if (activity > 0.25 && p.matchDry > tiny && p.matchWet > tiny)
        p.residualDb += activity*alpha(dt, 0.22)*(std::clamp(powerDb(p.matchDry/p.matchWet), -2.5, 2.5) - p.residualDb);
    else if (gap)
        p.residualDb *= std::exp(-dt/0.22);
}

SpectralBalance::Energy SpectralBalance::configure(int channel, const Profile& linked, const Profile& separate, double mix) noexcept
{
    auto& eq = equalisers[channel];
    PeakValues requested {}, shares {}, numerator {}, denominator {};
    for (int i = 0; i < peaks; ++i)
    {
        requested[i] = blend(linked.tonalDb[i] + linked.onsetDb[i],
                             separate.tonalDb[i] + separate.onsetDb[i], mix);
        shares[i] = requested[i]*peakWeight[i];
    }
    for (int i = 0; i < peaks; ++i)
    {
        // Recover local contrast lost to the broad bells in one bounded step.
        // Each section may only contribute in the requested direction.
        double fitted = 0.0;
        for (int j = 0; j < peaks; ++j) fitted += overlap[peakSpacing*i][j]*shares[j];
        const double gain = std::clamp(shares[i] + 0.70*(requested[i]-fitted),
                                       std::min(0.0, requested[i]), std::max(0.0, requested[i]));
        const double a = fromDb(0.5*gain);
        numerator[i] = a*a - 1.0;
        denominator[i] = 1.0/(a*a) - 1.0;
        const double g = warp[i], k = inverseQ[i]/a;
        const double damping = 1.0/(1.0 + g*(k+g));
        const double output = damping * inverseQ[i] * (a - 1.0/a);
        // Both normalised coefficients interpolate on the same clock. The
        // pole and zero pairs retain positive damping throughout the ramp.
        auto& peak = eq.peaks[i];
        peak.dampingStep = (damping - peak.damping)/interval;
        peak.outputStep = (output - peak.output)/interval;
    }
    eq.residual.set(fromDb(blend(linked.residualDb, separate.residualDb, mix)), interval);
    if constexpr (tuning::enableBandwidthExtension)
    {
        eq.lowSend.set(blend(linked.lowSend, separate.lowSend, mix), interval);
        for (int i = 0; i < 2; ++i)
            eq.trebleSend[i].set(blend(linked.trebleSend[i], separate.trebleSend[i], mix), interval);
    }
    // Exact endpoint power transfer at each analysis centre. For a bell with
    // squared detuning D it is (D + A^2)/(D + 1/A^2), with overlap = 1/(1+D).
    // Multiply first, then divide once per band. Both EQ and match ramp to
    // their endpoints over the same four milliseconds.
    Energy result {};
    const auto& input = analysis[channel];
    for (int j = 0; j < bands; ++j)
    {
        double num = 1.0, den = 1.0;
        for (int i = 0; i < peaks; ++i)
        {
            num *= 1.0 + overlap[j][i]*numerator[i];
            den *= 1.0 + overlap[j][i]*denominator[i];
        }
        result.dry += input.matchPower[j];
        result.wet += input.matchPower[j]*(num/den);
    }
    // Unresolved energy (including a fresh onset or energy beyond the bank)
    // contributes unity to the prediction until there is spectral evidence.
    const double uncovered = std::max(0.0, input.matchInput-result.dry);
    result.dry += uncovered;
    result.wet += uncovered;
    return result;
}
}
