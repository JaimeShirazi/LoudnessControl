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
constexpr auto halfBand = HalfBandDecimator::sides;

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

void SpectralBalance::prepare(double rate, int channelCount, int hop, const std::array<BiquadCoefficients, 2>& coefficients)
{
    channels = channelCount;
    kWeight = coefficients;
    interval = 2*hop;
    sampleSeconds = 1.0/rate;
    crestAllowance = fromDb(tuning::balanceV11::crestAllowanceDb);
    spectrum.prepare(rate, channelCount);
    spectrumTaps.resize(static_cast<std::size_t>(hop));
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
    if constexpr (tuning::enableBandwidthExtension) extension.prepare(rate, channels);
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
        attackFollow[bands] = alpha(1.0/localRate, std::max(0.0008, 0.65/hz));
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
        const double hz = centreHz[peakSpacing*j];
        const double omega = 2.0*pi*hz/rate;
        warp[j] = std::tan(0.5*omega);
        upperBlend[j] = smooth((hz-1700.0)/3200.0);
        legacyBells.inverseQ[j] = 0.50 * omega/std::sin(omega);
        wideBells.inverseQ[j] = legacyBells.inverseQ[j]*(1.0 + 1.35*upperBlend[j]);
    }
    for (auto* fit : { &legacyBells, &wideBells })
        for (int i = 0; i < peaks; ++i)
        {
            double sum = 0.0;
            for (int j = 0; j < peaks; ++j)
            {
                const double u = warp[i]/warp[j];
                const double detune = (u - 1.0/u)/fit->inverseQ[j];
                fit->overlap[i][j] = 1.0/(1.0 + detune*detune);
                sum += fit->overlap[i][j];
            }
            fit->weight[i] = 1.0/sum;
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
    Bands attackVoice {}, attackSong {};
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
        const double song = std::pow(10.0, 0.1*musicReferenceDensityDb(hz));
        for (int level = 0; level <= deepest; ++level)
        {
            const auto octave = octaves[level];
            const auto zz = z*z;
            for (int j = octave.first; j < octave.first + octave.count; ++j)
            {
                const auto& c = bandpass[j];
                const double power = std::norm(c.b0*(1.0-zz) / (1.0 + c.a1*z + c.a2*zz));
                const double band = weight * power*power;
                attackVoice[j] += voice * weight*power;
                attackSong[j] += song * weight*power;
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
    totalSpeech = totalMusic = 0.0;
    for (int j = 0; j < bands; ++j) { totalSpeech += attackVoice[j]; totalMusic += attackSong[j]; }
    for (int j = 0; j < bands; ++j)
    {
        attackSpeech[j] = pooled(attackVoice, j)/totalSpeech;
        attackMusic[j] = pooled(attackSong, j)/totalMusic;
    }
    for (int j = 0; j < bands; ++j) { pooledSpeech[j] = pooled(speech, j); pooledMusic[j] = pooled(music, j); }
}

void SpectralBalance::reset() noexcept
{
    analysis = {}; profiles = {}; equalisers = {}; matches = {};
    for (auto& state : profiles)
    {
        state.minimum.fill(std::numeric_limits<double>::infinity());
        state.previousMinimum = state.minimum;
        state.shape = state.previousShare = music;
    }
    for (auto& eq : equalisers)
    {
        eq.match.set(1.0, 1, true);
        for (int j = 0; j < peaks; ++j)
        {
            const double g = warp[j];
            eq.peaks[j].damping.set(1.0/(1.0 + g*(legacyBells.inverseQ[j]+g)), 1, true);
        }
    }
    if constexpr (tuning::enableBandwidthExtension) extension.reset();
    generatorWasActive = false;
    separateReady = false;
    enable.set(0.0, 1, true);
    crestMix = 1.0;
    recentDryPeak = 0.0;
    running = false;
    minAge = pitchAge = position = eqTail = 0;
}

void SpectralBalance::setParameters(const parameters::Values& p) noexcept
{
    amount = std::clamp(p.spectralIndependence * 0.01, 0.0, 1.0);
    if (amount > 0.0) eqTail = 2*interval;
    independence = std::clamp(p.stereoIndependence * 0.01, 0.0, 1.0);
    speed = std::clamp(p.spectralSpeed() * 0.01, 0.0, 1.0);
    directWeight = adaptiveTiming ? 0.0 : smooth((amount - 0.75)/0.25) * smooth((speed - 0.75)/0.25);
    if constexpr (tuning::enableBandwidthExtension)
    {
        generatorWanted = p.bandwidthExtension > 0.0f;
        generatorMix.set(std::clamp(static_cast<double>(p.bandwidthExtension), 0.0, 1.0), fadeSamples, !running);
    }
    const bool active = amount > 0.0 || (tuning::enableBandwidthExtension && generatorWanted);
    if (active) running = true;
    if (!running) return;
    // With the gate disabled, use a conservative target-relative floor for learning EQ.
    const double threshold = blend(std::max(-95.0, p.target - 52.0), std::min(p.silence, p.target), p.silenceAmount);
    gatePower = std::pow(10.0, (threshold + 0.691) / 10.0);
    enable.set(active ? 1.0 : 0.0, fadeSamples);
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
            const double first = c.filter(x, state[0]), y = c.filter(first, state[1]);
            a.attack[j] += attackFollow[j]*(first*first - a.attack[j]);
            a.power[j] += meterFollow[j]*(y*y - a.power[j]);
        }
        if (level == pitchTap) a.pitch.push(x);
        if (level == deepest || !a.tree[level].push(x)) break;
    }
}

void SpectralBalance::process(Stereo* programme, Weighted* weighted, int count, AudioPoint* historyPoints) noexcept
{
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    if (diagnostics.pitchFrame)
        for (int i = 0; i < count; ++i)
        {
            if (harmonicTracker.push(programme[i])) diagnostics.pitchFrame(diagnostics.context,harmonicTracker.frame());
            if (diagnostics.pitchSample) diagnostics.pitchSample(diagnostics.context);
        }
#endif
    while (count > 0 && running)
    {
        const int n = std::min(count, interval-position);
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < channels; ++ch)
            {
                const double y = weighted[i][ch];
                collect(analysis[ch], y);
                analysis[ch].dry += y*y;
            }
        position += n;
        if (position == interval) { update(); position = 0; }
        render(programme, weighted, n, historyPoints);
        if (historyPoints != nullptr) historyPoints += n;
        programme += n; weighted += n; count -= n;
    }
    if (spectrum.isActive())
        for (int i = 0; i < count; ++i)
            spectrum.push(programme[i], programme[i], programme[i]);
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    if (diagnostics.emit)
        for (int i = 0; i < count; ++i)
        {
            const auto tap = diagnostics.tap;
            diagnostics.emit(diagnostics.context, tap == Tap::preEq || tap == Tap::postEq ? programme[i]
                               : tap == Tap::match ? Stereo {1.0f, 1.0f} : Stereo {});
        }
#endif
}

void SpectralBalance::shape(Stereo& programme, Weighted& weighted, double wet, double generated,
                            SpectrumTaps* taps) noexcept
{
    if constexpr (tuning::enableBandwidthExtension)
    {
        if (generatorWasActive && generated == 0.0)
        {
            extension.reset();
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
    // In extension-only operation the neutral bell cascade costs no audio-rate
    // work. After automation, let one control update and its ramp finish first.
    const int activePeaks = eqTail > 0 ? peaks : 0;
    if (taps != nullptr) taps->tonalActive = activePeaks > 0 && wet > 0.0;
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    Stereo tapped {};
#endif
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& eq = equalisers[ch];
        const double input = programme[ch], dryK = weighted[ch];
        double x = input;
        for (int j = 0; j < activePeaks; ++j)
        {
            auto& peak = eq.peaks[j];
            const double g = warp[j];
            const double drive = peak.bandState + g*(x - peak.lowState);
            const double band = peak.damping.next() * drive;
            const double low = peak.lowState + g*band;
            peak.bandState = 2.0*band - peak.bandState;
            peak.lowState = 2.0*low - peak.lowState;
            x += peak.output.next() * drive;
        }
        BandwidthExtension::Generated parts {};
        if (taps != nullptr) taps->tonal[ch] = finiteFloat(input + wet*(x-input));
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        double airSend = 0.0;
        const double eqOutput = input + wet*(x-input);
#endif
        if constexpr (tuning::enableBandwidthExtension)
            if (generated > 0.0)
            {
                BandwidthExtension::TrebleSends sends;
                for (int i = 0; i < BandwidthExtension::regions; ++i) sends[i] = eq.trebleSend[i].next();
                parts = extension.generate(input, ch, eq.lowSend.next(), sends);
                x += generated*(parts.bass + parts.treble);
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
                airSend = sends.back();
#endif
            }
        programme[ch] = finiteFloat(input + wet*(x - input));
        const double delta = programme[ch] - input;
        weighted[ch] = dryK + filterSample(filterSample(delta, kWeight[0], eq.deltaK[0]), kWeight[1], eq.deltaK[1]);
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        if (diagnostics.emit)
        {
            const double gain = generated*wet;
            switch (diagnostics.tap)
            {
                case Tap::preEq: tapped[ch] = finiteFloat(input); break;
                case Tap::postEq: tapped[ch] = finiteFloat(eqOutput); break;
                case Tap::bass: tapped[ch] = finiteFloat(gain*parts.bass); break;
                case Tap::treble: tapped[ch] = finiteFloat(gain*parts.treble); break;
                case Tap::generated: tapped[ch] = finiteFloat(gain*(parts.bass+parts.treble)); break;
                case Tap::airSend: tapped[ch] = finiteFloat(airSend); break;
                case Tap::evidence11k:
                    tapped[ch] = finiteFloat(blend(profiles[0].upperEvidence, profiles[ch+1].upperEvidence,
                                                   channels == 2 ? independence : 0.0));
                    break;
                case Tap::eq4k:
                case Tap::eq11k:
                {
                    const int i = std::min(diagnostics.tap == Tap::eq4k ? 14 : 17, peaks-1);
                    const auto request = [this, i](const Profile& profile)
                    {
                        return adaptiveTiming ? requestedDb(profile, i)
                                              : blend(profile.tonalDb[i], profile.directDb[i], directWeight);
                    };
                    tapped[ch] = finiteFloat(amount*blend(request(profiles[0]), request(profiles[ch+1]),
                                                          channels == 2 ? independence : 0.0));
                    break;
                }
                default: break;
            }
        }
#endif
    }
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    if (diagnostics.emit && diagnostics.tap != Tap::match) diagnostics.emit(diagnostics.context, tapped);
#endif
    if (amount == 0.0 && eqTail > 0 && --eqTail == 0)
        for (auto& eq : equalisers)
            for (auto& peak : eq.peaks) peak.bandState = peak.lowState = 0.0;
}

double SpectralBalance::matchLevel(Match& m, Energy e, double seconds) noexcept
{
    // Both meters see exactly the same source samples. A source level change
    // scales both energies together. Only an insertion gain error needs trim.
    const auto integrate = [&](Energy& average, double tau)
    {
        const double follow = alpha(seconds, tau);
        average.dry += follow*(e.dry-average.dry);
        average.wet += follow*(e.wet-average.wet);
    };
    const bool steadyMatch = adaptiveTiming && amount > 0.0;
    integrate(m.fast, blend(0.012, 0.006, directWeight));
    integrate(m.slow, steadyMatch ? tuning::balanceV11::levelMatchSeconds : blend(0.040, 0.022, directWeight));
    if (m.fast.dry < 0.04*gatePower || m.fast.wet < tiny)
    {
        m.db *= std::exp(-seconds/0.25);
        return m.db;
    }
    const auto ratio = [](Energy v) { return powerDb((v.dry+tiny)/(v.wet+tiny)); };
    const double slow = ratio(m.slow);
    const double transient = steadyMatch ? smooth((powerDb(m.fast.dry/(m.slow.dry+tiny))-1.5)/6.0) : 0.0;
    // Preserve the spectral balance between hits and backing material. Use
    // fast level evidence only to restrain excess gain during a source rise.
    const double trim = steadyMatch ? transient*std::clamp(ratio(m.fast)-slow, -3.0, 0.0)
                                    : 0.75*std::clamp(ratio(m.fast)-slow, -4.0, 4.0);
    const double target = std::clamp(slow + trim, -16.0, 16.0);
    const double error = target-m.db;
    const double move = std::min(blend(200.0, 340.0, directWeight)*seconds, std::max(0.0, std::abs(error)-0.06));
    m.db += std::copysign(move, error);
    return m.db;
}

void SpectralBalance::render(Stereo* programme, Weighted* weighted, int count, AudioPoint* historyPoints) noexcept
{
    std::array<Energy, 2> measured {};
    auto matchMix = enable;
    const bool showSpectrum = spectrum.isActive();
    const bool captureStages = showSpectrum || historyPoints != nullptr;
    const bool protectCrest = adaptiveTiming && amount > 0.0;
    double dryPeak = 0.0, wetPeak = 0.0, dryAtWetPeak = 0.0;
    int wetPeakIndex = 0;
    double wet = 0.0;
    for (int i = 0; i < count; ++i)
    {
        for (int ch = 0; ch < channels; ++ch) measured[ch].dry += weighted[i][ch]*weighted[i][ch];
        wet = enable.next();
        const double generated = tuning::enableBandwidthExtension ? generatorMix.next() : 0.0;
        auto* taps = captureStages ? &spectrumTaps[i] : nullptr;
        if (taps != nullptr || protectCrest)
            spectrumTaps[i].input = programme[i];
        if (taps != nullptr)
        {
            taps->extension = wet*generated > 0.0;
        }
        shape(programme[i], weighted[i], wet, generated, taps);
        for (int ch = 0; ch < channels; ++ch)
        {
            measured[ch].wet += weighted[i][ch]*weighted[i][ch];
            if (protectCrest)
            {
                const double dry = spectrumTaps[i].input[ch], post = programme[i][ch];
                dryPeak = std::max(dryPeak, std::abs(dry));
                if (std::abs(post) > wetPeak)
                {
                    wetPeak = std::abs(post);
                    dryAtWetPeak = post < 0.0 ? -dry : dry;
                    wetPeakIndex = i;
                }
            }
        }
    }
    const double seconds = count*sampleSeconds;
    Energy linked {};
    for (int ch = 0; ch < channels; ++ch)
    {
        measured[ch].dry /= count; measured[ch].wet /= count;
        linked.dry += measured[ch].dry; linked.wet += measured[ch].wet;
    }
    const double shared = matchLevel(matches[0], linked, seconds);
    double peakTrim = 0.0;
    for (int ch = 0; ch < channels; ++ch)
    {
        const auto e = measured[ch];
        const double db = channels == 2 ? blend(shared, matchLevel(matches[ch+1], {2.0*e.dry, 2.0*e.wet}, seconds), independence)
                                        : shared;
        const double trim = fromDb(db);
        equalisers[ch].match.set(trim, count);
        peakTrim = std::max(peakTrim, trim);
    }
    double insertion = protectCrest ? crestMix : 1.0, insertionStep = 0.0;
    int insertionSamples = count;
    if (protectCrest)
    {
        // Use the audio already buffered for the next render. Reduce the
        // insertion on excessive crests, preserving the original waveform.
        recentDryPeak = std::max(dryPeak, recentDryPeak*std::exp(-seconds/tuning::balanceV11::crestMemorySeconds));
        const double candidate = wetPeak*peakTrim;
        const double ceiling = recentDryPeak*crestAllowance;
        const double admitted = candidate > ceiling
            ? std::clamp((ceiling-dryAtWetPeak)/(candidate-dryAtWetPeak), 0.0, 1.0) : 1.0;
        const double follow = alpha(seconds, tuning::balanceV11::crestRecoverySeconds);
        if (admitted < insertion) insertionSamples = wetPeakIndex + 1;
        crestMix = admitted < insertion ? admitted : blend(insertion, admitted, follow);
        insertionStep = (crestMix-insertion)/insertionSamples;
    }
    else
    {
        crestMix = 1.0;
        recentDryPeak = 0.0;
    }
    for (int i = 0; i < count; ++i)
    {
        const double mix = matchMix.next();
        if (i < insertionSamples) insertion += insertionStep;
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        Stereo trim {};
#endif
        for (int ch = 0; ch < channels; ++ch)
        {
            auto& eq = equalisers[ch];
            const double input = programme[i][ch];
            const double gain = blend(1.0, eq.match.next(), mix);
            const double matched = input*gain;
            if (insertion < 1.0)
            {
                const double dry = spectrumTaps[i].input[ch];
                programme[i][ch] = finiteFloat(blend(dry, matched, insertion));
            }
            else
                programme[i][ch] = finiteFloat(matched);
            if (captureStages)
            {
                auto& taps = spectrumTaps[i];
                if (taps.extension)
                {
                    // Show the Tonal path through the same final gain and
                    // insertion mix. With BWE alone, the middle tap is dry.
                    const double dry = taps.input[ch];
                    taps.tonal[ch] = taps.tonalActive
                        ? finiteFloat(blend(dry, taps.tonal[ch] * gain, insertion)) : taps.input[ch];
                }
            }
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
            trim[ch] = finiteFloat(gain);
#endif
            const double delta = programme[i][ch]-input;
            weighted[i][ch] += filterSample(filterSample(delta, kWeight[0], eq.matchK[0]), kWeight[1], eq.matchK[1]);
        }
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        if (diagnostics.emit && diagnostics.tap == Tap::match) diagnostics.emit(diagnostics.context, trim);
#endif
        if (captureStages)
        {
            const auto& taps = spectrumTaps[i];
            const auto& tonal = taps.extension ? taps.tonal : programme[i];
            if (showSpectrum) spectrum.push(taps.input, tonal, programme[i]);
            if (historyPoints != nullptr) historyPoints[i].history.afterTonal = tonal;
        }
    }
    if (amount == 0.0 && !(tuning::enableBandwidthExtension && generatorWanted) && wet == 0.0) reset();
}

void SpectralBalance::update() noexcept
{
    Bands sum {}, attackSum {};
    double dry = 0.0, weightedPeriod = 0.0;
    const bool separate = channels == 2 && independence > 0.0;
    if (separate && !separateReady) profiles[1] = profiles[2] = profiles[0];
    separateReady = separate;
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& a = analysis[ch];
        if (pitchAge == 0) a.periodic = a.dry/interval > gatePower*0.1
                                     ? a.pitch.periodicity(pitchWindow, shortestLag, longestLag) : 0.0;
        for (int j = 0; j < bands; ++j)
        {
            sum[j] += a.power[j];
            attackSum[j] += a.attack[j];
        }
        dry += a.dry; weightedPeriod += a.dry*a.periodic;
        if (separate)
        {
            Bands stereoPower {}, stereoAttack {};
            for (int j = 0; j < bands; ++j)
            {
                stereoPower[j] = 2.0*a.power[j];
                stereoAttack[j] = 2.0*a.attack[j];
            }
            estimate(profiles[ch+1], stereoPower, stereoAttack, 2.0*a.dry/interval, a.periodic);
        }
        a.dry = 0.0;
    }
    estimate(profiles[0], sum, attackSum, dry/interval, weightedPeriod/std::max(tiny, dry));
    if constexpr (tuning::enableBandwidthExtension)
        if (generatorWanted) extension.trackBass(sum.data(), attackSum.data(), centreHz.data(), bands, dt, speed, interval);
    if (separate)
        for (int ch = 0; ch < channels; ++ch)
            configure(ch, ch+1, profiles[ch+1], independence);
    else
        configure(0, channels, profiles[0], 0.0);
    if (++minAge == minLength) minAge = 0;
    if (++pitchAge == pitchInterval) pitchAge = 0;
}

void SpectralBalance::estimate(Profile& p, const Bands& measured, const Bands& attack, double dry, double periodic) noexcept
{
    p.recent = std::max(dry, p.recent*std::exp(-dt/2.0));
    const double floor = std::max(gatePower, p.recent * 0.0016);
    const double activity = smooth((powerDb(dry / std::max(tiny, floor)) - 0.5) / 7.0);
    p.quietTime = activity < 0.1 ? std::min(10.0, p.quietTime + dt) : 0.0;
    // An inter-syllable dip is a poor noise sample. Hold the EQ through short
    // gaps; the sends remain gated by current activity.
    const bool gap = p.quietTime >= 0.12;
    Bands fast {}, reliable {};
    double mid = 0.0, total = 0.0, attackTotal = 0.0;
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
        attackTotal += attack[j];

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

    const double timing = adaptiveTiming ? blend(tuning::balanceV11::slowTiming, tuning::balanceV11::fastTiming, compressorSpeed)
                                         : speed;
    const double slow = (1.0-timing)*(1.0-timing);
    const double broadRise = powerDb((attackTotal+gatePower)/(p.fluxDry+gatePower));
    if (p.quietTime > 0.45) p.acquisition = 0.0;
    p.acquisition = std::min(2.0, p.acquisition + dt*activity);
    // Wait for the local analysis filters to fill. Seed from consecutive
    // foreground observations while the programme is still being acquired.
    const auto acquiring = [&](int j)
    {
        const double age = p.acquisition-bandDelay[j];
        const double startup = smooth(age/0.018)*(1.0-smooth((age-0.115-0.16*slow)/(0.14+0.22*slow)));
        return adaptiveTiming ? startup : std::max(startup, p.changes[j/peakSpacing].acquire);
    };
    const double seedFollow = alpha(dt, 0.019+0.15*slow);
    const double learning = alpha(dt, adaptiveTiming ? 0.60 : 0.26 + 1.5*slow);
    const double confirmedLearning = alpha(dt, adaptiveTiming ? 0.20 : 0.060 + 0.48*slow);
    const double learnOnset = adaptiveTiming && p.acquisition > 0.060 ? 1.0 - 0.8*smooth((broadRise-3.0)/8.0) : 1.0;
    if (p.quietTime > 0.45) p.mass *= std::exp(-dt/0.22);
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
        const double confirmTime = std::max(bandDelay[j], 0.032 + 0.060*periodic);
        const double confirmed = smooth((std::abs(age) - confirmTime)/0.035);
        double bounded = std::min(held, blend(2.5*(baseline+seed), 1.0, confirmed));
        // A strong hit can push every other band's relative share down.
        // Limit that loss of established evidence until it persists.
        if (adaptiveTiming) bounded = std::max(bounded, 0.65*baseline*(1.0-confirmed));
        const double acquire = acquiring(j);
        const double follow = blend(blend(learning, confirmedLearning, confirmed), seedFollow, acquire);
        const double observation = adaptiveTiming ? bounded : blend(bounded, held, acquire);
        p.shape[j] += activity*learnOnset*follow*(observation-baseline);
        shapeTotal += p.shape[j];
    }
    for (int j = 0; j < bands; ++j) p.shape[j] /= std::max(tiny, shapeTotal);
    const double fallback = adaptiveTiming ? 0.0 : alpha(dt, 0.30 + slow);
    const double maskedCut = adaptiveTiming ? 0.0 : alpha(dt, 0.006 + 0.070*slow);
    const double maskedLift = adaptiveTiming ? 0.0 : alpha(dt, 0.012 + 0.16*slow);
    const double onsetAttack = alpha(dt, 0.0012 + 0.020*slow);
    const double onsetRelease = alpha(dt, (adaptiveTiming ? 0.015 : 0.009) + 0.018*slow);
    const double fluxFollow = alpha(dt, 0.045), maskDecay = std::exp(-dt/(adaptiveTiming ? 0.010 : 0.004));
    const double evidenceRise = alpha(dt, 0.024), longFall = alpha(dt, 0.42), shortFall = alpha(dt, 0.07);
    const double initialFollow = adaptiveTiming ? 0.0 : alpha(dt, 0.022+0.15*slow);
    const double baselineFollow = adaptiveTiming ? alpha(dt, tuning::balanceV11::baselineSeconds) : 0.0;
    const double liveFollow = adaptiveTiming ? alpha(dt, blend(0.048, 0.003, timing)) : 0.0;
    const double liveRelease = adaptiveTiming ? alpha(dt, blend(0.150, 0.065, timing)) : 0.0;
    const double quietDecay = p.quietTime > 0.45 ? std::exp(-dt/0.25) : 1.0;
    p.fluxDry += fluxFollow*(attackTotal-p.fluxDry);
    for (int j = 0; j < bands; j += peakSpacing)
    {
        const int i = j/peakSpacing;
        const double hz = centreHz[j];
        const double tonal = pooled(p.shape, j), immediate = pooled(fast, j);
        const double reference = blend(pooledMusic[j], pooledSpeech[j], voice);
        const double tonalDb = powerDb(reference/std::max(tiny, tonal));
        // A full-mix reference can mistake an instrument's upper harmonics for excess.
        // Allow more natural variation on the cut side, especially for music.
        const double presence = smooth((hz-1000.0)/2200.0) * (1.0-0.65*voice);
        const double cutTolerance = 0.9 + 4.5*presence;
        const double signalQuality = pooled(reliable, j);
        const double population = signalQuality*smooth(immediate/(0.025*reference+tiny));
        const double currentEvidence = signalQuality*smooth(immediate/(std::min(0.025*reference,0.20*tonal)+tiny));
        // A dip in foreground energy makes the boost estimate uncertain. Let
        // sustained upper-band evidence survive short gaps between partials.
        auto& memory = p.liftEvidence[i];
        const double evidenceFall = hz >= 3000.0 ? longFall : shortFall;
        memory += (currentEvidence > memory ? evidenceRise : evidenceFall)*(currentEvidence-memory);
        const double credibility = std::max(currentEvidence, memory);
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
        if (j/peakSpacing == std::min(17, peaks-1)) p.upperEvidence = credibility;
#endif
        // Upper octaves can be weak and still be consistently occupied. Their
        // learned occupancy determines how much EQ is useful. Instantaneous
        // evidence determines when that request may move.
        const double upper = smooth((hz-3000.0)/3500.0);
        const double occupancy = tonal/(tonal+0.018*reference+tiny);
        const double lift = std::max(0.0, tonalDb-0.9);
        double sustained = tonalDb > 0.0 ? blend(population*lift, occupancy*std::min(16.0,lift), upper)
                                        : std::min(0.0, tonalDb+cutTolerance);
        if (adaptiveTiming)
        {
            // Large body boosts can dominate the mix and rotate the phase
            // of nearby bass. Keep full reach in the occupied upper edge.
            const double excess = std::max(0.0, sustained-tuning::balanceV11::bodyLiftKneeDb);
            sustained -= (1.0-upper)*(1.0-tuning::balanceV11::bodyLiftAboveKnee)*excess;
        }
        const double edge = std::min(smooth((hz-32.0)/48.0), 1.0-smooth((hz-12000.0)/7000.0));
        const double error = edge * std::clamp(sustained, -12.0 + 8.0*presence, 16.0);
        // First-section energy arrives earlier than the narrower two-section
        // tonal measurement. Its reference was integrated through that tap.
        const double attackRef = blend(attackMusic[j], attackSpeech[j], voice);
        const double power = pooled(attack, j);
        const double bed = pooled(p.noise, j) + 0.12*gatePower*attackRef + tiny;
        const double rise = powerDb((power+bed)/(p.fluxPower[i]+bed));
        const double edgeDb = powerDb((power+bed)/(p.previousPower[i]+bed));
        const double audible = smooth((power/bed - 1.0)/5.0);
        const double specific = smooth((rise - std::max(0.0, broadRise) - 0.5)/5.0);
        const double protection = periodic*(1.0-smooth((hz-1500.0)/3500.0));
        const double attackEdge = smooth((edgeDb-1.2)/5.0)*smooth((rise-1.5)/5.0);
        const double mask = audible*attackEdge*(1.0 - 0.85*protection*(1.0-smooth((broadRise-4.0)/8.0)));
        auto& opportunity = p.opportunity[i];
        opportunity = std::max(mask, maskDecay*opportunity);
        p.previousPower[i] = power;
        p.fluxPower[i] += fluxFollow*(power - p.fluxPower[i]);

        if (adaptiveTiming)
        {
            // Give established tone the lift. A drop in local share often
            // means a competing hit has arrived elsewhere in the spectrum.
            const double target = confidence*error;
            const double follow = blend(baselineFollow, seedFollow, acquiring(j));
            const double evidence = target > 0.0 ? blend(1.0, credibility, upper) : 1.0;
            auto& baseline = p.tonalDb[i];
            baseline += activity*evidence*follow*(target - baseline);
            baseline *= quietDecay;
            const double supportFloor = 0.05*reference + tiny;
            const double localDb = powerDb((tonal + supportFloor)/(immediate + supportFloor));
            const double residual = std::clamp(localDb + 0.5, -tuning::balanceV11::maximumFastCutDb, 0.0);
            const double live = edge*activity*confidence*timing*signalQuality*residual;
            auto& local = p.directDb[i];
            local += (live < local ? liveFollow : liveRelease)*(live - local);

            // An attack can briefly suspend an established lift when that
            // region is already rising. Overlapping cuts share one budget.
            const double fastDb = powerDb(attackRef*(attackTotal+tiny)/(power+tiny));
            const double cut = edge*std::clamp(fastDb + 1.2 + 2.0*presence, -12.0, 0.0);
            const double onset = cut < 0.0 ? activity*opportunity*specific*(0.35 + 0.65*timing)
                                                    * std::min(0.0, cut-baseline) : 0.0;
            const double liftPressure = activity*opportunity*smooth((rise-2.0)/6.0)*(0.30 + 0.55*timing);
            const double attackTarget = std::min(onset, -liftPressure*std::max(0.0, baseline));
            auto& transient = p.onsetDb[i];
            transient += (attackTarget < transient ? onsetAttack : onsetRelease)*(attackTarget-transient);
            p.eqRequestDb[i] = baseline + std::min(local, transient);
            continue;
        }

        // Capture the pre-onset share, then check the band's new level AFTER
        // the attack. A single spike cannot open this acquisition window.
        auto& change = p.changes[i];
        constexpr double window = 0.18;
        if (change.remaining <= 0.0 && p.acquisition > 0.35 && activity > 0.5 &&
            audible*attackEdge > 0.30 && rise > 4.0)
        {
            change.anchor = change.background;
            change.remaining = window;
        }
        // Familiar note attacks recur above the mean. Compare against the
        // recent upper envelope so each repetition does not seed a new scene.
        change.background += (immediate > change.background ? evidenceRise : longFall)*(immediate-change.background);
        change.acquire = 0.0;
        if (change.remaining > 0.0)
        {
            const double bedShare = 0.012*reference + tiny;
            const double step = powerDb((immediate+bedShare)/(change.anchor+bedShare));
            const double persistence = smooth((window-change.remaining-0.040)/0.030);
            change.acquire = activity*speed*persistence*smooth(change.remaining/0.045)*smooth((step-4.0)/5.0);
            change.remaining -= dt;
        }
        const double fastDb = powerDb(attackRef*(attackTotal+tiny)/(power+tiny));
        // Recompute the candidate on every tick. Only move rapidly while
        // the event is local and a stronger correction still has support.
        const double target = confidence*error;
        const double diff = target-p.tonalDb[i];
        const double support = target*diff <= 0.0 || target*fastDb >= 0.0 ? 1.0 : 0.20;
        const double slew = dt*blend(8.0, 2.2, protection)*(0.32 + 0.68*speed);
        const double exposed = activity*std::clamp(fallback*diff, -slew, slew);
        const double masked = (diff > 0.0 ? maskedLift : maskedCut)*diff;
        const double initial = std::clamp(initialFollow*diff, -dt*125.0, dt*125.0);
        const double evidenceForMove = target > 0.0 ? blend(1.0, credibility, upper) : 1.0;
        p.tonalDb[i] += evidenceForMove*blend(blend(exposed, masked, opportunity*support), initial, activity*acquiring(j));
        if (p.quietTime > 0.45) p.tonalDb[i] *= quietDecay;

        // A broadband onset can mask a move without requesting transient
        // attenuation. Cut only a local excess that rose above its surround.
        const double cut = edge*std::clamp(fastDb + 1.2 + 2.0*presence, -12.0, 0.0);
        const double onset = cut < 0.0 ? opportunity*specific*(0.35 + 0.65*speed)
                                       * std::min(0.0, cut-p.tonalDb[i]) : 0.0;
        p.onsetDb[i] += (onset < p.onsetDb[i] ? onsetAttack : onsetRelease)*(onset - p.onsetDb[i]);

        if (directWeight > 0.0)
        {
            // At the fast corner, measure the error against the current
            // spectrum. The faster first section can lead a local cut, but
            // gains on weak bands still need reliable current occupancy.
            const double currentDb = powerDb(reference/std::max(tiny, immediate));
            const double cutDb = std::min(currentDb, blend(currentDb, fastDb, 0.45));
            const double attenuation = std::clamp(cutDb + 0.30, -18.0, 0.0);
            const double occupied = signalQuality*smooth(immediate/(0.16*reference+tiny));
            const double boost = attenuation < 0.0 ? 0.0 : occupied*std::clamp(currentDb - 0.55, 0.0, 14.0);
            const double request = edge*activity*(attenuation + boost);
            auto& direct = p.directDb[i];
            const double time = request < direct ? 0.006 : 0.016;
            direct += alpha(dt, std::max(time, 0.8/hz))*(request - direct);
        }
        else
            p.directDb[i] = p.tonalDb[i] + p.onsetDb[i];
    }
    if (adaptiveTiming) smoothRequests(p);
    if constexpr (tuning::enableBandwidthExtension)
        if (generatorWanted)
            updateSends(p, fast, reliable, voice, activity, adaptiveTiming ? (1.0-speed)*(1.0-speed) : slow);
}

void SpectralBalance::smoothRequests(Profile& p) const noexcept
{
    using namespace tuning::balanceV11;
    const double smoothing = 1.0 - speedSmoothing*compressorSpeed
                                 - amount*(amountSmoothing + compressionSmoothing*compressionMask);
    // Two short sweeps on the half-octave log grid. The symmetric kernel
    // broadens the requests without adding filters to the audio-rate path.
    const double spread = 0.60*smoothing*smoothing;
    auto& response = p.eqRequestDb;
    PeakValues forward {};
    forward[0] = response[0];
    for (int i = 1; i < peaks; ++i)
        forward[i] = blend(response[i], forward[i-1], spread);
    double backward = response[peaks-1];
    for (int i = peaks-1; i >= 0; --i)
    {
        const double local = response[i];
        backward = blend(local, backward, spread);
        response[i] = (forward[i] + backward - (1.0-spread)*local)/(1.0+spread);
    }
    // Keep the broad treble response on the main Speed clock. A moving
    // slope is carried by differences between nearby requests, so only
    // that detail follows a longer envelope and retains its DC gain.
    const auto contour = response;
    const double detailFollow = alpha(dt, 0.065);
    for (int i = 0; i < peaks; ++i)
    {
        if (upperBlend[i] == 0.0) continue;
        const auto sample = [&](int offset) { return contour[std::clamp(i+offset, 0, peaks-1)]; };
        const double broad = (sample(-3) + sample(3) + 4.0*(sample(-2) + sample(2))
                            + 7.0*(sample(-1) + sample(1)) + 8.0*contour[i]) / 32.0;
        const double detail = contour[i] - broad;
        auto& held = p.upperDetailDb[i];
        held += detailFollow*(detail-held);
        response[i] += upperBlend[i]*(held-detail);
    }
}

void SpectralBalance::updateSends(Profile& p, const Bands& fast, const Bands& reliable, double voice,
                                  double activity, double slow) noexcept
{
    // Index zero is the bass receiver. The subsequent octaves serve as
    // donors, receivers, or both.
    std::array<double, 5> energy {}, strongest {}, corrected {}, targetShare {}, contrast {}, reliableEnergy {};
    double bassDonor = 0.0, body = 0.0;
    for (int j = 0; j < bands; ++j)
    {
        const double hz = centreHz[j];
        if (hz >= 325.0 && hz < 650.0) body += fast[j];
        const int region = hz < 220.0 ? 0 : hz < 1400.0 ? 1 : hz < 2800.0 ? 2 : hz < 5600.0 ? 3 : 4;
        if (hz >= 35.0 && hz <= 16000.0 && (region != 1 || hz >= 650.0))
        {
            const double share = fast[j];
            energy[region] += share;
            strongest[region] = std::max(strongest[region], share);
            reliableEnergy[region] += share*reliable[j];
            if (j > 0) contrast[region] += std::abs(share-fast[j-1]);
            targetShare[region] += blend(music[j], speech[j], voice);
            // Use the broad EQ curve commanded on this
            // tick. Both paths read dry measurements, avoiding feedback.
            const int i = j/peakSpacing, next = std::min(i+1, peaks-1);
            const double eqDb = blend(requestedDb(p, i), requestedDb(p, next),
                                      double(j%peakSpacing)/peakSpacing);
            corrected[region] += share*(amount > 0.0 ? fromDb(2.0*amount*eqDb) : 1.0);
        }
        if (hz >= 80.0 && hz <= 950.0) bassDonor += fast[j]*reliable[j];
    }
    const auto followSend = [&](double& current, double destination)
    {
        current += alpha(dt, destination > current ? 0.016+0.036*slow : 0.009)*(destination-current);
        if (current < 1.0e-6) current = 0.0;
    };
    // Estimate the slope on the populated side of each donor. This separates
    // a continuing instrumental roll-off from a cutoff after a full octave.
    const double envelopeFollow = alpha(dt, 0.045+0.040*slow);
    p.envelope[0] += envelopeFollow*(body-p.envelope[0]);
    for (int i = 0; i < 5; ++i) p.envelope[i+1] += envelopeFollow*(energy[i]-p.envelope[i+1]);
    double influence = amount;
#if defined(LOUDNESS_CLI_DIAGNOSTICS)
    if (diagnostics.targetOverride >= 0.0) influence = diagnostics.targetOverride;
#endif
    const double bassGoal = blend(0.32*bassDonor, targetShare[0], influence);
    const double bassRoom = smooth((bassGoal-corrected[0])/(bassGoal+tiny));
    followSend(p.lowSend, activity*(0.16+0.80*bassRoom)*smooth(bassDonor/0.08));
    for (int i = 0; i < BandwidthExtension::regions; ++i)
    {
        const int donor = i+1, receiver = i+2;
        const double power = energy[donor];
        const double before = i == 0 ? p.envelope[0] : p.envelope[donor];
        const double local = p.envelope[donor+1];
        const double tilt = std::clamp(local/(before+tiny), 0.012, 0.90);
        const double goal = blend(tilt*local, targetShare[receiver], influence);
        // Only foreground structure counts fully towards an occupied
        // octave. Unstructured donors also receive a smaller budget.
        const double detail = smooth(contrast[donor]/(power+tiny));
        const double useful = blend(0.65, 1.0, smooth(contrast[receiver]/(energy[receiver]+tiny)));
        const double room = std::max(0.0, goal-useful*corrected[receiver]);
        const double rolloff = smooth((0.60-tilt)/0.55);
        const double support = blend(local, std::max(0.16*tilt*local, 1.6*p.envelope[receiver+1]), rolloff);
        const double lift = std::min(1.0, std::sqrt(std::min(room,support)/(local+tiny)));
        const double clean = reliableEnergy[donor]/(power+tiny);
        // A single exposed partial supplies pitch evidence but little
        // evidence about the missing envelope of an entire upper octave.
        const double breadth = smooth((power/(strongest[donor]+tiny)-1.0)/2.0);
        double budget = 0.055+(0.44+0.44*breadth)*lift;
        if (i < 2)
        {
            // A single strong donor can otherwise lay a second melody over
            // the instrument's body. The residual receiving octave provides
            // an amplitude scale for new partials in the presence range.
            const double sparse = 1.0-breadth;
            const double original = std::sqrt(p.envelope[receiver+1]/(local+tiny));
            const double ceiling = 0.055+1.35*original+0.10*breadth;
            const double exposed = i == 0 ? 0.90+0.10*sparse : rolloff*(0.6+0.4*sparse);
            budget = blend(budget, std::min(budget,ceiling), exposed);
        }
        followSend(p.trebleSend[i], activity*clean*(0.24+0.76*detail)*budget*smooth(power/0.003));
    }
}

double SpectralBalance::requestedDb(const Profile& profile, int peak) const noexcept
{
    if (adaptiveTiming) return profile.eqRequestDb[peak];
    return blend(profile.tonalDb[peak] + profile.onsetDb[peak], profile.directDb[peak], directWeight);
}

void SpectralBalance::configure(int firstChannel, int endChannel, const Profile& separate, double mix) noexcept
{
    const auto& linked = profiles[0];
    if constexpr (tuning::enableBandwidthExtension)
        for (int ch = firstChannel; ch < endChannel; ++ch)
        {
            auto& eq = equalisers[ch];
            eq.lowSend.set(blend(linked.lowSend, separate.lowSend, mix), interval);
            for (int i = 0; i < BandwidthExtension::regions; ++i)
                eq.trebleSend[i].set(blend(linked.trebleSend[i], separate.trebleSend[i], mix), interval);
        }
    // The generator can run on its own. Fit the bells through their existing
    // fade to unity, then leave the neutral coefficients in place.
    if (eqTail == 0) return;
    const auto& fit = adaptiveTiming ? wideBells : legacyBells;
    PeakValues requested {}, shares {};
    for (int i = 0; i < peaks; ++i)
    {
        const double shared = requestedDb(linked, i);
        requested[i] = amount*(mix == 0.0 ? shared : blend(shared, requestedDb(separate, i), mix));
        shares[i] = requested[i]*fit.weight[i];
    }
    for (int i = 0; i < peaks; ++i)
    {
        // Recover local contrast lost to the broad bells in one bounded step.
        // Each section may only contribute in the requested direction.
        double fitted = 0.0;
        for (int j = 0; j < peaks; ++j) fitted += fit.overlap[i][j]*shares[j];
        const double gain = std::clamp(shares[i] + 0.70*(requested[i]-fitted),
                                       std::min(0.0, requested[i]), std::max(0.0, requested[i]));
        const double a = fromDb(0.5*gain);
        const double g = warp[i], k = fit.inverseQ[i]/a;
        const double damping = 1.0/(1.0 + g*(k+g));
        const double output = damping * fit.inverseQ[i] * (a - 1.0/a);
        // Both normalised coefficients interpolate on the same clock. The
        // pole and zero pairs retain positive damping throughout the ramp.
        for (int ch = firstChannel; ch < endChannel; ++ch)
        {
            auto& peak = equalisers[ch].peaks[i];
            peak.damping.set(damping, interval/2);
            peak.output.set(output, interval/2);
        }
    }
}
}
