#include "LoudnessLeveller.h"

namespace loudness::dsp
{
namespace
{
constexpr double calibration = -0.691;
constexpr double pi = 3.14159265358979323846;

double lufs(double power, double floorPower) noexcept
{
    return calibration + 10.0 * std::log10(std::max(power, floorPower));
}

double response(double dt, double tau) noexcept { return -std::expm1(-dt / tau); }
}

double LoudnessLeveller::Biquad::apply(double x, const Coefficients& c) noexcept
{
    const double y = c.b0 * x + z1;
    z1 = c.b1 * x - c.a1 * y + z2;
    z2 = c.b2 * x - c.a2 * y;
    return y;
}

double LoudnessLeveller::Meter::weighted(double x, int ch, const std::array<Coefficients, 2>& c) noexcept
{
    return highPass[ch].apply(shelf[ch].apply(x, c[0]), c[1]);
}

double LoudnessLeveller::Meter::power(const Stereo& x, int count,
                                      const std::array<Coefficients, 2>& c) noexcept
{
    double sum = 0.0;
    for (int ch = 0; ch < count; ++ch)
    {
        const double y = weighted(x[ch], ch, c);
        sum += y * y;
    }
    return sum;
}

void LoudnessLeveller::CycleAverage::reset() noexcept
{
    lastSample = sum = power = mismatch = reference = 0.0;
    write = compared = length = lastLength = 0;
    started = regular = false;
    std::fill(delay.begin(), delay.end(), 0.0);
}

void LoudnessLeveller::CycleAverage::observe(double x, double square, int shortest,
                                            int longest, double agreement) noexcept
{
    if (lastSample <= 0.0 && x > 0.0)
    {
        const double measured = length > 0 ? sum / length : 0.0;
        regular = started && length >= shortest && length <= longest
               && std::abs(length - lastLength) <= tuning::cyclePeriodTolerance * length
               && std::max(power, measured) <= agreement * std::min(power, measured);
        started = true;
        lastLength = length;
        power = measured;
        length = 0;
        sum = 0.0;
    }
    if (length <= longest) { ++length; sum += square; }
    else regular = false;
    if (regular)
    {
        int read = write - lastLength;
        if (read < 0) read += static_cast<int>(delay.size());
        const double predicted = delay[read];
        const double error = x - predicted;
        mismatch += error * error;
        reference += predicted * predicted;
        ++compared;
    }
    delay[write] = x;
    if (++write == static_cast<int>(delay.size())) write = 0;
    lastSample = x;
}

void LoudnessLeveller::prepare(double sampleRate, int channelCount, int hopSamples)
{
    rate = sampleRate;
    channels = channelCount;
    hop = hopSamples;
    hopSeconds = hop / rate;
    automationSamples = std::max(1, static_cast<int>(std::lround(tuning::automationSeconds * rate)));
    automationHops = std::max(1, static_cast<int>(std::ceil(tuning::automationSeconds / hopSeconds)));
    staleHops = std::max(1, static_cast<int>(std::ceil(tuning::staleSeconds / hopSeconds)));
    shortestCycle = static_cast<int>(std::floor(rate / tuning::maxCycleHz));
    longestCycle = static_cast<int>(std::ceil(rate / tuning::minCycleHz));
    for (auto& cycle : cycles) cycle.delay.resize(static_cast<std::size_t>(longestCycle + 2));
    cycleAgreement = std::pow(10.0, tuning::cycleAgreementLu / 10.0);
    edgeRatio = std::pow(10.0, tuning::edgeToleranceLu / 10.0);
    floorPower = std::pow(10.0, (tuning::estimatorFloorLufs - calibration) / 10.0);

    // BS.1770 Annex 1 shelf and RLB high-pass. Bilinear coefficients at the
    // actual sample rate; these reproduce the two specified 48 kHz sections.
    const double k = std::tan(pi * 1681.974450955533 / rate);
    const double q = 0.7071752369554196, vh = fromDb(3.999843853973347);
    const double vb = std::pow(vh, 0.4996667741545416);
    const double den = 1.0 + k / q + k * k;
    coefficients[0] = { (vh + vb * k / q + k*k) / den, 2.0 * (k*k - vh) / den,
                        (vh - vb * k / q + k*k) / den, 2.0 * (k*k - 1.0) / den,
                        (1.0 - k / q + k*k) / den };
    const double h = std::tan(pi * 38.13547087602444 / rate);
    const double damp = h / 0.5003270373238773, norm = 1.0 + damp + h*h;
    coefficients[1] = { 1.0, -2.0, 1.0, 2.0 * (h*h - 1.0) / norm, (1.0 - damp + h*h) / norm };
    for (auto& item : timeline) item.signal.resize(static_cast<std::size_t>(hop));
    ready.resize(static_cast<std::size_t>(hop));
    reset();
}

void LoudnessLeveller::reset() noexcept
{
    for (auto& c : cycles) c.reset();
    inputMeter = {}; adjustedMeter = {}; correctedMeter = {};
    meterHistory = {};
    for (auto& item : timeline)
    {
        item.input = item.adjusted = item.anchorDb = 0.0;
        item.channelPower = {};
        item.hasSignal = item.excluded = false;
    }
    std::fill(ready.begin(), ready.end(), AudioPoint {});
    pos = 0; index = 0; nextDisplay = 0.0;
    memoryPower = correctionDb = boundaryDb = 0.0;
    memoryValid = lastExcluded = false;
    quietHops = staleHops;
    activeHops = 0;
}

void LoudnessLeveller::setParameters(const parameters::Values& p, bool initialise) noexcept
{
    pregain.set(fromDb(p.pregain), automationSamples, initialise);
    commandedCeiling = static_cast<float>(fromDb(p.limiterTarget));
    ceiling.set(commandedCeiling, automationSamples, initialise);
    limiterSpeed.set(p.limiterSpeed * 0.01, automationSamples, initialise);
    target.set(p.target, automationHops, initialise);
    speed.set(p.speed * 0.01, automationHops, initialise);
    downward.set(p.downward * 0.01, automationHops, initialise);
    upward.set(p.upward * 0.01, automationHops, initialise);
    threshold.set(p.silence, automationHops, initialise);
    gate = p.silenceEnabled;
    limiterOn = p.limiterEnabled;
}

AudioPoint LoudnessLeveller::push(const Stereo& dry, HistoryQueue& history) noexcept
{
    auto& current = at(index);
    const AudioPoint result = ready[pos];
    auto& s = current.signal[pos];
    const double trim = pregain.next();
    s.audio = {};
    for (int ch = 0; ch < channels; ++ch) s.audio[ch] = finiteFloat(dry[ch] * trim);
    const double bound = std::min(commandedCeiling, ceiling.next());
    s.ceiling = limiterOn ? static_cast<float>(bound) : 0.0f;
    s.limiterSpeed = static_cast<float>(limiterSpeed.next());

    current.input += inputMeter.power(dry, channels, coefficients);
    for (int ch = 0; ch < channels; ++ch)
    {
        const double y = adjustedMeter.weighted(s.audio[ch], ch, coefficients);
        const double square = y * y;
        current.channelPower[ch] += square;
        current.hasSignal = current.hasSignal || s.audio[ch] != 0.0f;
        cycles[ch].observe(y, square, shortestCycle, longestCycle, cycleAgreement);
    }
    if (pos == hop / 2)
    {
        const double aim = target.next();
        current.curve = { aim, speed.next(), downward.next(), upward.next(),
                          std::min(aim, threshold.next()), gate };
    }

    if (++pos == hop)
    {
        finishHop(history);
        pos = 0;
        ++index;
        auto& next = at(index);
        next.input = 0.0;
        next.channelPower = {};
        next.hasSignal = false;
    }
    return result;
}

double LoudnessLeveller::localPower(std::int64_t centre, int radius, bool useGate) noexcept
{
    const double reference = at(centre).evidence;
    if (reference <= floorPower) return reference;
    double weights = radius + 1.0, sum = weights * reference;
    for (int direction : { -1, 1 })
        for (int d = 1; d <= radius; ++d)
        {
            const auto n = centre + direction * d;
            if (n < 0) break;
            const auto& neighbour = at(n);
            if (useGate && neighbour.excluded) break;
            const double power = neighbour.evidence;
            // Bilateral weighting in power: a loud edit must not dominate
            // the estimate on its quiet side. Similar samples keep full weight.
            const double similarity = std::min(1.0, edgeRatio * std::min(power, reference)
                                                          / std::max(power, reference));
            const double w = (radius + 1 - d) * similarity * similarity;
            sum += w * power;
            weights += w;
        }
    return sum / weights;
}

double LoudnessLeveller::stabilisedPower(const Hop& item, double local) const noexcept
{
    return item.cycleTrust * item.cyclePower + (1.0 - item.cycleTrust) * local;
}

void LoudnessLeveller::finishHop(HistoryQueue& history) noexcept
{
    auto& current = at(index);
    current.input /= hop;
    current.adjusted = (current.channelPower[0] + current.channelPower[1]) / hop;
    current.evidence = current.hasSignal ? current.adjusted : 0.0;
    current.cyclePower = 0.0;
    current.cycleTrust = current.hasSignal ? 1.0 : 0.0;
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& cycle = cycles[ch];
        if (current.channelPower[ch] > floorPower * hop)
        {
            // Repeatability at the same waveform phase distinguishes a quiet
            // part of a bass cycle from a real cut in the programme level.
            const double budget = tuning::cycleMatchRms * tuning::cycleMatchRms * cycle.reference;
            const double trust = cycle.regular && cycle.compared == hop && budget > 0.0
                               ? std::clamp(2.0 * (1.0 - cycle.mismatch / budget), 0.0, 1.0) : 0.0;
            current.cycleTrust = std::min(current.cycleTrust, trust);
            current.cyclePower += cycle.power;
        }
        cycle.mismatch = cycle.reference = 0.0;
        cycle.compared = 0;
    }
    if (index < 1) return;
    auto& classified = at(index - 1);
    classified.excluded = classified.curve.gate
                       && lufs(stabilisedPower(classified, localPower(index - 1, 1, false)), floorPower) < classified.curve.threshold;
    const auto centre = index - 1 - tuning::localRadius;
    if (centre < 0) return;
    estimate(centre);
    if (centre > 0) render(centre - 1, history);
}

void LoudnessLeveller::estimate(std::int64_t n) noexcept
{
    auto& item = at(n);
    const auto& p = item.curve;
    const double slow = 1.0 - p.speed;
    const bool hasEvidence = !item.excluded && item.evidence > floorPower;
    bool seed = false;
    double confidence = 1.0;
    double liftBound = std::numeric_limits<double>::infinity();
    double desired = correctionDb;
    if (hasEvidence)
    {
        const double fresh = stabilisedPower(item, localPower(n, tuning::localRadius, true));
        seed = !memoryValid || quietHops >= staleHops;
        activeHops = seed ? 1 : std::min(activeHops + 1, staleHops);
        confidence = static_cast<double>(activeHops) / staleHops;
        if (seed) memoryPower = fresh;
        else
        {
            // Exactly one local observation at 100%; a 400 ms IIR at 0%.
            const double tau = hopSeconds * std::expm1(slow * confidence * std::log1p(tuning::slowMemorySeconds / hopSeconds));
            const double alpha = tau > 0.0 ? response(hopSeconds, tau) : 1.0;
            memoryPower = (1.0 - alpha) * memoryPower + alpha * fresh;
        }
        quietHops = 0;
        memoryValid = true;
        const auto gainFor = [&](double power)
        {
            const double level = lufs(power, floorPower);
            return level > p.target ? p.down * (p.target - level)
                                    : p.up * (p.target - (p.gate ? std::max(level, p.threshold) : level));
        };
        desired = gainFor(memoryPower);
        // A weak consonant must not lend its entire make-up gain to a much
        // louder vowel. Leave slow settings room for natural syllable dynamics.
        liftBound = std::max(0.0, gainFor(fresh) + tuning::edgeToleranceLu);
    }
    else
    {
        quietHops = std::min(quietHops + 1, staleHops);
        if (item.excluded) desired = p.up * (p.target - p.threshold);
        // With the gate off, digital zero has no level from which to infer gain.
        // Hold the last correction through zero and reseed after a sustained gap.
    }

    const bool cutting = desired < correctionDb;
    const double fastest = cutting ? tuning::fastCutSeconds : tuning::fastLiftSeconds;
    const double slowest = cutting ? tuning::slowCutSeconds : tuning::slowLiftSeconds;
    const double tau = fastest * std::pow(slowest / fastest, slow * confidence);
    correctionDb = seed ? desired : correctionDb + response(hopSeconds, tau) * (desired - correctionDb);
    if (p.gate) liftBound = std::min(liftBound, p.up * (p.target - p.threshold));
    correctionDb = std::min(correctionDb, liftBound);
    item.anchorDb = correctionDb;
}

void LoudnessLeveller::render(std::int64_t n, HistoryQueue& history) noexcept
{
    const auto& item = at(n);
    const auto& next = at(n + 1);
    const double sum = item.evidence + next.evidence;
    double fraction = sum > floorPower ? next.evidence / sum : 0.5;
    if (item.excluded != next.excluded) fraction = item.excluded ? 1.0 : 0.0;
    const double endDb = item.anchorDb + fraction * (next.anchorDb - item.anchorDb);
    if (n == 0) boundaryDb = item.anchorDb;

    // Anchor the gain at each hop centre. Place a large boundary adjustment
    // on the quieter side of an edit or in its pause, away from the voiced tail.
    double gain = fromDb(boundaryDb);
    const int half = hop / 2;
    double ratio = fromDb((item.anchorDb - boundaryDb) / half);
    double outPower = 0.0;
    for (int i = 0; i < hop; ++i)
    {
        if (i == half)
        {
            gain = fromDb(item.anchorDb);
            ratio = fromDb((endDb - item.anchorDb) / (hop - half));
        }
        auto s = item.signal[i];
        for (int ch = 0; ch < channels; ++ch) s.audio[ch] = finiteFloat(s.audio[ch] * gain);
        outPower += correctedMeter.power(s.audio, channels, coefficients);
        ready[i] = s;
        gain *= ratio;
    }
    boundaryDb = endDb;

    meterHistory[static_cast<std::size_t>(n % tuning::meterHops)] = { item.input, item.adjusted, outPower / hop };
    const double sample = static_cast<double>(n) * hop;
    if (sample < nextDisplay && item.excluded == lastExcluded) return;
    if (sample >= nextDisplay) nextDisplay += rate / tuning::historyHz;
    lastExcluded = item.excluded;
    std::array<double, 3> power {};
    for (const auto& entry : meterHistory)
        for (int k = 0; k < 3; ++k) power[k] += entry[k];
    const auto count = static_cast<double>(std::min<std::int64_t>(n + 1, tuning::meterHops));
    const auto level = [&](int k) { return static_cast<float>(lufs(power[k] / count, floorPower)); };
    history.publish({ sample / rate, level(0), level(1), level(2), item.excluded });
}
}
