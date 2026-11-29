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
    onsetHops = std::max(1.0, tuning::onsetConfirmSeconds / hopSeconds);
    acquisitionHops = std::max(staleHops, 1 + static_cast<int>(std::ceil(onsetHops)));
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
    spectral.prepare(rate, channels, hop, coefficients);
    for (auto& item : timeline)
    {
        item.signal.resize(static_cast<std::size_t>(hop));
        item.programme.resize(static_cast<std::size_t>(hop));
    }
    ready.resize(static_cast<std::size_t>(hop));
    reset();
}

void LoudnessLeveller::reset() noexcept
{
    for (auto& c : cycles) c.reset();
    inputMeter = {}; adjustedMeter = {}; correctedMeter = {}; keyMeter = {};
    keyChannels = transitionLeft = 0;
    lastAppliedGain = transitionGain = 1.0;
    meterHistory = {};
    meterHasProgramme = {};
    spectral.reset();
    readyFrame.time = -1.0;
    for (auto& item : timeline)
    {
        item.input = item.adjusted = item.anchorDb = 0.0;
        item.channelPower = item.programmePower = {};
        item.detectorChannels = 0;
        item.peak = 0.0;
        item.hasSignal = item.excluded = item.restart = item.reroute = false;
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

void LoudnessLeveller::setDetectorChannels(int count, bool initialise) noexcept
{
    if (count == keyChannels) return;
    keyChannels = count;
    keyMeter = {};
    for (auto& cycle : cycles) cycle.reset();
    if (!initialise)
    {
        at(index).restart = true;
        at(index).reroute = true;
    }
}

AudioPoint LoudnessLeveller::push(const Stereo& dry, HistorySample& marker, const Stereo& key) noexcept
{
    auto& current = at(index);
    const AudioPoint result = ready[pos];
    if (pos == 0) marker = readyFrame;
    auto& s = current.signal[pos];
    const double trim = pregain.next();
    s.audio = {};
    for (int ch = 0; ch < channels; ++ch) s.audio[ch] = finiteFloat(dry[ch] * trim);
    current.programme[pos] = s.audio;
    const double bound = std::min(commandedCeiling, ceiling.next());
    s.ceiling = limiterOn ? static_cast<float>(bound) : 0.0f;
    s.limiterSpeed = static_cast<float>(limiterSpeed.next());

    current.input += inputMeter.power(dry, channels, coefficients);
    std::array<double, 2> filtered {};
    for (int ch = 0; ch < channels; ++ch)
    {
        filtered[ch] = adjustedMeter.weighted(s.audio[ch], ch, coefficients);
        current.programmePower[ch] += filtered[ch] * filtered[ch];
    }
    if (keyChannels != 0)
    {
        s.audio = {};
        for (int ch = 0; ch < keyChannels; ++ch)
        {
            s.audio[ch] = finiteFloat(key[ch] * trim);
            filtered[ch] = keyMeter.weighted(s.audio[ch], ch, coefficients);
        }
    }
    const int detectorChannels = keyChannels != 0 ? keyChannels : channels;
    current.detectorChannels = std::max(current.detectorChannels, detectorChannels);
    for (int ch = 0; ch < detectorChannels; ++ch)
    {
        const double y = filtered[ch];
        const double square = y * y;
        current.channelPower[ch] += square;
        current.peak = std::max(current.peak, std::abs(static_cast<double>(s.audio[ch])));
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
        finishHop();
        pos = 0;
        ++index;
        auto& next = at(index);
        next.input = 0.0;
        next.channelPower = next.programmePower = {};
        next.detectorChannels = 0;
        next.peak = 0.0;
        next.restart = next.reroute = false;
    }
    return result;
}

double LoudnessLeveller::localPower(std::int64_t centre, int past, int preview, bool useGate) noexcept
{
    const auto& item = at(centre);
    const double reference = item.evidence;
    if (reference <= floorPower) return reference;
    double weight = 1.0, powerSum = reference;
    double time = 0.0, level = 0.0, time2 = 0.0, level2 = 0.0, cross = 0.0;
    for (int direction : { -1, 1 })
    {
        const int extent = direction < 0 ? past : preview;
        for (int d = 1; d <= extent; ++d)
        {
            const auto n = centre + direction * d;
            if (n < 0 || at(direction < 0 ? n+1 : n).restart) break;
            const auto& neighbour = at(n);
            if (useGate && neighbour.excluded) break;
            const double power = neighbour.evidence;
            if (power <= floorPower) break;
            const double similarity = std::min(1.0, edgeRatio * std::min(power, reference)
                                                               / std::max(power, reference));
            const double w = similarity * similarity / (1.0 + 0.5 * d);
            weight += w;
            powerSum += w * power;
            const double t = direction * d, v = neighbour.levelDb - item.levelDb;
            time += w*t; level += w*v; time2 += w*t*t; level2 += w*v*v; cross += w*t*v;
        }
    }
    const double average = powerSum / weight;
    if (!useGate) return average;
    const double vt = time2 - time*time/weight, vl = level2 - level*level/weight;
    if (vt < 1.0e-6 || vl < 1.0e-6) return average;
    const double covariance = cross - time*level/weight;
    const double fit = std::clamp(covariance*covariance/(vt*vl), 0.0, 1.0);
    // A fitted dB ramp recovers the level at the current hop. Random slopes
    // stay on the power average. Never extrapolate past an abrupt level edit.
    const double intercept = std::clamp((level - covariance/vt*time)/weight, -3.0, 3.0);
    const double trend = reference * fromDb(2.0*intercept);
    return average + fit*(trend-average);
}

double LoudnessLeveller::stabilisedPower(const Hop& item, double local) const noexcept
{
    return item.cycleTrust * item.cyclePower + (1.0 - item.cycleTrust) * local;
}

void LoudnessLeveller::finishHop() noexcept
{
   #if LOUDNESS_PROFILE
    profile::Stage stage { &profile::Callback::hopUs };
   #endif
    auto& current = at(index);
    current.input /= hop;
    current.adjusted = (current.channelPower[0] + current.channelPower[1]) / hop;
    current.hasSignal = current.peak > 0.0;
    current.evidence = current.hasSignal ? current.adjusted : 0.0;
    current.levelDb = lufs(current.evidence, floorPower);
    current.cyclePower = 0.0;
    current.cycleTrust = current.hasSignal ? 1.0 : 0.0;
    for (int ch = 0; ch < current.detectorChannels; ++ch)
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
                       && lufs(stabilisedPower(classified, localPower(index - 1, 1, 1, false)), floorPower) < classified.curve.threshold;
    const auto centre = index - 1 - tuning::previewHops;
    if (centre < 0) return;
    estimate(centre);
    if (centre > 0) render(centre - 1);
}

double LoudnessLeveller::Curve::gainFor(double level) const noexcept
{
    return level > target ? down * (target - level)
                          : up * (target - (gate ? std::max(level, threshold) : level));
}

double LoudnessLeveller::onsetGainBound(std::int64_t n, double timbreDb) noexcept
{
    const auto& item = at(n);
    const auto& p = item.curve;
    // A partial first hop or a quiet consonant is weak evidence for a
    // large boost. Look at the imminent onset without averaging it away.
    double top = item.levelDb, bottom = top, previous = top, peak = item.peak;
    double rise = 0.0;
    int observations = 1;
    for (int d=1; d<=tuning::previewHops; ++d)
    {
        const auto& next = at(n+d);
        if (next.restart || next.excluded || next.evidence <= floorPower) break;
        const double step = next.levelDb - previous;
        rise = d == 1 ? step : std::min(rise, step);
        top = std::max(top, next.levelDb);
        bottom = std::min(bottom, next.levelDb);
        peak = std::max(peak, next.peak);
        previous = next.levelDb;
        ++observations;
    }
    const double age = std::min(1.0, activeHops / onsetHops);
    const double agreement = observations == tuning::previewHops+1
        ? std::clamp(2.0 - (top-bottom)/tuning::onsetStableLu, 0.0, 1.0) : 0.0;
    const double trust = std::max(age, agreement);
    const double forecast = top + (observations > 2 ? std::clamp(rise, 0.0, tuning::maxForecastLu) : 0.0);
    const double peakHeadroom = std::max(0.0, p.target + tuning::onsetCrestDb - 20.0*std::log10(peak));
    // Make the necessary cut before the first loud vowel, even at a slow setting.
    const double imminent = p.gainFor(forecast + timbreDb);
    if (imminent < 0.0) return imminent;
    return std::min(imminent*trust, peakHeadroom) + age*tuning::edgeToleranceLu;
}

void LoudnessLeveller::estimate(std::int64_t n) noexcept
{
    auto& item = at(n);
    const auto& p = item.curve;
    const double slow = 1.0 - p.speed;
    if (item.restart)
    {
        memoryValid = false;
        quietHops = staleHops;
        activeHops = 0;
        spectral.reset();
    }
    const bool hasEvidence = !item.excluded && item.evidence > floorPower;
    bool seed = false;
    double confidence = 1.0;
    double liftBound = std::numeric_limits<double>::infinity();
    double desired = correctionDb;
    double localGain = correctionDb;
    if (hasEvidence)
    {
        const double fresh = stabilisedPower(item, localPower(n, tuning::pastHops, tuning::previewHops, true));
        seed = !memoryValid || quietHops >= staleHops;
        activeHops = seed ? 1 : std::min(activeHops + 1, acquisitionHops);
        confidence = std::min(1.0, static_cast<double>(activeHops) / staleHops);
        if (seed) { memoryPower = fresh; spectral.reset(); }
        else
        {
            const double tau = hopSeconds * std::expm1(slow * confidence * std::log1p(tuning::slowMemorySeconds / hopSeconds));
            const double alpha = tau > 0.0 ? response(hopSeconds, tau) : 1.0;
            memoryPower = (1.0 - alpha) * memoryPower + alpha * fresh;
        }
        quietHops = 0;
        memoryValid = true;
        if (n > 0 && std::abs(item.levelDb - at(n-1).levelDb) > 1.5*tuning::edgeToleranceLu)
            spectral.interrupt();
        const double timbreDb = spectral.observe(item.signal, item.detectorChannels);
        const double freshDb = lufs(fresh, floorPower) + timbreDb;
        localGain = p.gainFor(freshDb);
        desired = p.gainFor(lufs(memoryPower, floorPower) + timbreDb);
        liftBound = std::max(0.0, localGain + tuning::edgeToleranceLu);

        if (activeHops <= onsetHops)
            liftBound = std::min(liftBound, onsetGainBound(n, timbreDb));
        else if (confidence < 1.0)
            liftBound = std::min(liftBound, localGain + slow*confidence*confidence*tuning::edgeToleranceLu);
    }
    else
    {
        spectral.interrupt();
        quietHops = std::min(quietHops + 1, staleHops);
        if (!item.hasSignal && quietHops >= staleHops) memoryValid = false;
        if (item.excluded)
            desired = memoryValid && item.hasSignal ? p.up * (p.target-p.threshold) : std::min(correctionDb, 0.0);
        else if (!memoryValid) desired = 0.0;
    }

    const bool cutting = desired < correctionDb;
    const double fastest = cutting ? tuning::fastCutSeconds : tuning::fastLiftSeconds;
    const double slowest = cutting ? tuning::slowCutSeconds : tuning::slowLiftSeconds;
    const double tau = fastest * std::pow(slowest / fastest, slow * confidence);
    correctionDb = seed ? desired : correctionDb + response(hopSeconds, tau) * (desired - correctionDb);
    if (p.gate) liftBound = std::min(liftBound, p.up * (p.target - p.threshold));
    correctionDb = std::min(correctionDb, liftBound);
    // Keep the slow contour on small variations. Correct a fraction of large
    // residual errors locally so a slow release cannot magnify a level edit.
    const double difference = localGain - correctionDb;
    const double excess = std::max(0.0, std::abs(difference) - 0.5*tuning::edgeToleranceLu);
    const double immediate = hasEvidence ? slow*tuning::slowEdgeShare*std::copysign(excess, difference) : 0.0;
    item.anchorDb = std::min(correctionDb + immediate, liftBound);
}

void LoudnessLeveller::render(std::int64_t n) noexcept
{
    const auto& item = at(n);
    const auto& next = at(n + 1);
    const double sum = item.evidence + next.evidence;
    double fraction = sum > floorPower ? next.evidence / sum : 0.5;
    if (item.excluded != next.excluded) fraction = item.excluded ? 1.0 : 0.0;
    const double endDb = next.reroute ? item.anchorDb : item.anchorDb + fraction * (next.anchorDb - item.anchorDb);
    if (item.reroute)
    {
        transitionGain = lastAppliedGain;
        transitionLeft = automationSamples;
    }
    if (n == 0) boundaryDb = item.anchorDb;

    // Anchor the gain at each hop centre. Place a large boundary adjustment
    // on the quieter side of an edit or in its pause, away from the voiced tail.
    double gain = fromDb(boundaryDb);
    const int half = hop / 2;
    double ratio = fromDb((item.anchorDb - boundaryDb) / half);
    double outPower = 0.0;
    bool programmePresent = false;
    for (int i = 0; i < hop; ++i)
    {
        if (i == half)
        {
            gain = fromDb(item.anchorDb);
            ratio = fromDb((endDb - item.anchorDb) / (hop - half));
        }
        auto s = item.signal[i];
        programmePresent |= item.programme[i][0] != 0.0f || item.programme[i][1] != 0.0f;
        double applied = gain;
        if (transitionLeft > 0)
        {
            const double weight = static_cast<double>(transitionLeft--) / automationSamples;
            applied += weight * (transitionGain - gain);
        }
        lastAppliedGain = applied;
        for (int ch = 0; ch < channels; ++ch) s.audio[ch] = finiteFloat(item.programme[i][ch] * applied);
        if (channels == 1) s.audio[1] = 0.0f;
        outPower += correctedMeter.power(s.audio, channels, coefficients);
        ready[i] = s;
        gain *= ratio;
    }
    boundaryDb = endDb;

    const auto meterSlot = static_cast<std::size_t>(n % tuning::meterHops);
    meterHasProgramme[meterSlot] = programmePresent;
    meterHistory[meterSlot] = { item.input,
        (item.programmePower[0] + item.programmePower[1]) / hop, outPower / hop };
    const double sample = static_cast<double>(n) * hop;
    readyFrame.time = -1.0;
    if (sample < nextDisplay && item.excluded == lastExcluded) return;
    if (sample >= nextDisplay) nextDisplay += rate / tuning::historyHz;
    lastExcluded = item.excluded;
    std::array<double, 3> power {};
    for (const auto& entry : meterHistory)
        for (int k = 0; k < 3; ++k) power[k] += entry[k];
    const auto count = static_cast<double>(std::min<std::int64_t>(n + 1, tuning::meterHops));
    const auto level = [&](int k) { return static_cast<float>(lufs(power[k] / count, floorPower)); };
    readyFrame = { sample / rate, level(0), level(1), level(2), item.excluded, 0.0f,
                   std::find(meterHasProgramme.begin(), meterHasProgramme.end(), true) != meterHasProgramme.end() };
}
}
