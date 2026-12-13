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
    balanceContextFollow = response(hopSeconds, tuning::balanceV11::compressionContextSeconds);
    guardDecay = std::exp(-hopSeconds / 0.028);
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
    balance.prepare(rate, channels, hop, coefficients);
    spatial.prepare(rate, channels == 2);
    programmeK.resize(static_cast<std::size_t>(hop));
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
    adjustedMeter = {}; keyMeter = {};
    keyChannels = transitionLeft = 0;
    spectral.reset();
    balance.reset();
    spatial.reset();
    balanceDirty = true;
    cutShare = 0.5;
    compressionMask = 0.0;
    for (auto& item : timeline)
    {
        item.blendTrimDb = item.regularTrimDb = 0.0;
        item.levels = {};
        item.channelPower = {};
        item.detectorChannels = 0;
        item.restart = item.reroute = false;
    }
    std::fill(ready.begin(), ready.end(), AudioPoint {});
    pendingStart = pos = 0; index = 0;
    fullPath = regularPath = {};
    fullPath.lastApplied.fill(1.0);
    fullPath.transition = fullPath.lastApplied;
    regularPath = fullPath;
    memory = {};
}

void LoudnessLeveller::playbackStarted() noexcept
{
    finishPending();
    at(index).restart = true;
    balance.reset();
    cutShare = 0.5;
    compressionMask = 0.0;
    balanceDirty = true;
}

double LoudnessLeveller::balanceSpeed() const noexcept
{
    const double cut = balanceParameters.cutSpeed(), lift = balanceParameters.liftSpeed();
    return std::clamp(0.01*(lift + cutShare*(cut-lift)), 0.0, 1.0);
}

void LoudnessLeveller::setParameters(const parameters::Values& p, bool initialise, DspVersion version, bool captureHistory) noexcept
{
    captureBalanceHistory = captureHistory;
    pregain.set(fromDb(p.pregain), automationSamples, initialise);
    commandedCeiling = static_cast<float>(fromDb(p.limiterTarget));
    ceiling.set(commandedCeiling, automationSamples, initialise);
    limiterSpeed.set(p.limiterSpeed * 0.01, automationSamples, initialise);
    target.set(p.target, automationHops, initialise);
    cutSpeed.set(p.cutSpeed() * 0.01, automationHops, initialise);
    liftSpeed.set(p.liftSpeed() * 0.01, automationHops, initialise);
    downward.set(p.downward * 0.01, automationHops, initialise);
    upward.set(p.upward * 0.01, automationHops, initialise);
    threshold.set(p.silence, automationHops, initialise);
    silence.set(std::clamp(p.silenceCompress * 0.01, -1.0, 1.0), automationHops, initialise);
    adaptiveBalance = version == DspVersion::v1_1;
    balanceParameters = p;
    const double timing = adaptiveBalance ? balanceSpeed() : p.spectralSpeed() * 0.01;
    spatial.setParameters(p.stereoIndependence * 0.01, timing, initialise, adaptiveBalance && p.splitSpeed);
    balance.setCompressionContext(adaptiveBalance, timing, compressionMask);
    balanceParameters.stereoIndependence = 0.0f;
    balanceDirty = true;
    silenceAmount.set(std::clamp(static_cast<double>(p.silenceAmount), 0.0, 1.0), automationHops, initialise);
    limiterOn = p.limiterAmount > 0.0f;
}

void LoudnessLeveller::setDetectorChannels(int count, bool initialise) noexcept
{
    if (count == keyChannels) return;
    finishPending();
    keyChannels = count;
    keyMeter = {};
    for (auto& cycle : cycles) cycle.reset();
    if (!initialise)
    {
        at(index).restart = true;
        at(index).reroute = true;
    }
}

AudioPoint LoudnessLeveller::push(const Stereo& dry, const Stereo& key) noexcept
{
    auto& current = at(index);
    const AudioPoint result = ready[pos];
    auto& s = current.signal[pos];
    const double trim = pregain.next();
    s.history.pregainActive = trim != 1.0;
    s.audio = {};
    for (int ch = 0; ch < channels; ++ch) s.audio[ch] = finiteFloat(dry[ch] * trim);
    s.audio = spatial.process(s.audio);
    if (captureBalanceHistory) s.history.beforeTonal = s.history.afterTonal = s.audio;
    const double bound = std::min(commandedCeiling, ceiling.next());
    s.ceiling = limiterOn ? static_cast<float>(bound) : 0.0f;
    s.limiterSpeed = static_cast<float>(limiterSpeed.next());
    s.stereoIndependence = 0.0f;

    if (pos == pendingStart && balanceDirty)
    {
        balance.setParameters(balanceParameters);
        balanceDirty = false;
    }
    for (int ch = 0; ch < channels; ++ch)
        programmeK[pos][ch] = adjustedMeter.weighted(s.audio[ch], ch, coefficients);
    current.programme[pos] = s.audio;
    if (keyChannels != 0)
    {
        s.audio = {};
        for (int ch = 0; ch < keyChannels; ++ch)
            s.audio[ch] = finiteFloat(key[ch] * trim);
    }
    if (pos == hop / 2)
    {
        const double aim = target.next();
        current.curve = { aim, cutSpeed.next(), liftSpeed.next(), downward.next(), upward.next(),
                          std::min(aim, threshold.next()), silence.next(), 0.0, silenceAmount.next() };
    }

    if (++pos == hop)
    {
        finishPending();
        finishHop();
        pendingStart = pos = 0;
        ++index;
        auto& next = at(index);
        next.blendTrimDb = next.regularTrimDb = 0.0;
        next.channelPower = {};
        next.detectorChannels = 0;
        next.levels = {};
        next.restart = next.reroute = false;
    }
    return result;
}

void LoudnessLeveller::finishPending() noexcept
{
    if (pendingStart == pos) return;
    auto& current = at(index);
    // The acquisition hop is already buffered before the leveller can classify
    // it. Use these same samples for spectral preview and loudness matching.
    if (balance.isActive())
        balance.process(current.programme.data()+pendingStart, programmeK.data()+pendingStart, pos-pendingStart,
                        captureBalanceHistory ? current.signal.data()+pendingStart : nullptr);
    const int detectorChannels = keyChannels != 0 ? keyChannels : channels;
    current.detectorChannels = std::max(current.detectorChannels, detectorChannels);
    for (int i = pendingStart; i < pos; ++i)
    {
        auto& s = current.signal[i];
        if (keyChannels == 0) s.audio = current.programme[i];
        for (int ch = 0; ch < detectorChannels; ++ch)
        {
            const double y = keyChannels == 0 ? programmeK[i][ch] : keyMeter.weighted(s.audio[ch], ch, coefficients);
            const double square = y*y;
            current.channelPower[ch] += square;
            auto& channel = current.levels[ch+1];
            channel.peak = std::max(channel.peak, std::abs(static_cast<double>(s.audio[ch])));
            cycles[ch].observe(y, square, shortestCycle, longestCycle, cycleAgreement);
        }
    }
    pendingStart = pos;
}

double LoudnessLeveller::localPower(std::int64_t centre, int lane, int past, int preview, bool useGate) noexcept
{
    const auto& item = at(centre).levels[lane];
    const double reference = item.power;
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
            const auto& neighbour = at(n).levels[lane];
            if (useGate && neighbour.excluded) break;
            const double power = neighbour.power;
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

double LoudnessLeveller::stabilisedPower(const Evidence& item, double local) const noexcept
{
    return item.cycleTrust * item.cyclePower + (1.0 - item.cycleTrust) * local;
}

void LoudnessLeveller::finishHop() noexcept
{
   #if LOUDNESS_PROFILE
    profile::Stage stage { &profile::Callback::hopUs };
   #endif
    auto& current = at(index);
    auto& linked = current.levels[0];
    linked.cycleTrust = 1.0;
    for (int ch = 0; ch < current.detectorChannels; ++ch)
    {
        auto& level = current.levels[ch + 1];
        auto& cycle = cycles[ch];
        const double power = current.channelPower[ch] / hop;
        // In stereo each independent lane gets half the target power budget.
        // Equal left/right signals therefore have the same target at both endpoints.
        level.power = level.peak > 0.0 ? 2.0 * power : 0.0;
        level.levelDb = lufs(level.power, floorPower);
        linked.peak = std::max(linked.peak, level.peak);
        linked.power += power;
        if (power > floorPower)
        {
            const double budget = tuning::cycleMatchRms * tuning::cycleMatchRms * cycle.reference;
            level.cycleTrust = cycle.regular && cycle.compared == hop && budget > 0.0
                             ? std::clamp(2.0 * (1.0 - cycle.mismatch / budget), 0.0, 1.0) : 0.0;
            level.cyclePower = 2.0 * cycle.power;
            linked.cycleTrust = std::min(linked.cycleTrust, level.cycleTrust);
            linked.cyclePower += cycle.power;
        }
        cycle.mismatch = cycle.reference = 0.0;
        cycle.compared = 0;
    }
    if (linked.peak == 0.0) { linked.power = 0.0; linked.cycleTrust = 0.0; }
    linked.levelDb = lufs(linked.power, floorPower);
    if (index < 1) return;
    auto& classified = at(index - 1);
    const int lanes = channels == 2 && classified.detectorChannels == 2 ? 3 : 1;
    for (int lane = 0; lane < lanes; ++lane)
    {
        auto& level = classified.levels[lane];
        level.excluded = classified.curve.gate
            && lufs(stabilisedPower(level, localPower(index - 1, lane, 1, 1, false)), floorPower) < classified.curve.threshold;
    }
    const auto centre = index - 1 - tuning::previewHops;
    if (centre < 0) return;
    auto& centreHop = at(centre);
    estimate(centre, 0);
    if (adaptiveBalance)
    {
        // The settled regular compressor anchor trails the input by a few hops.
        // Use its sign for split timing, and ignore the silence envelope.
        const auto& level = centreHop.levels[0];
        const double db = !level.excluded && level.power > floorPower ? level.regularDb : 0.0;
        const double depth = std::min(1.0, std::abs(db) / tuning::balanceV11::fullMaskDb);
        const double strength = db < 0.0 ? centreHop.curve.down : centreHop.curve.up;
        const double cut = std::clamp(0.5 - 0.25*db, 0.0, 1.0);
        cutShare += balanceContextFollow*(cut - cutShare);
        compressionMask += balanceContextFollow*(depth*strength - compressionMask);
        const double speed = balanceSpeed();
        balance.setCompressionContext(true, speed, compressionMask);
        if (balanceParameters.splitSpeed && channels == 2)
            spatial.setTiming(speed, true);
    }
    if (channels == 2 && centreHop.detectorChannels == 2 && centreHop.curve.independence > 0.0)
    {
        estimate(centre, 1);
        estimate(centre, 2);
        const double mix = centreHop.curve.independence;
        if (mix < 1.0)
        {
            // The geometric gain blend gives the intended dB image width.
            // Restore the interpolated power budget, so the centre of the dial
            // doesn't introduce a level dip on an asymmetric stereo source.
            const auto trim = [&](double Evidence::*anchor)
            {
                const double linkedDb = centreHop.levels[0].*anchor;
                double blendedPower = 0.0, endpointPower = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto& level = centreHop.levels[ch+1];
                    const double gain = level.*anchor, power = level.power;
                    blendedPower += power * fromDb(2.0*(linkedDb + mix*(gain-linkedDb)));
                    endpointPower += power * ((1.0-mix)*fromDb(2.0*linkedDb) + mix*fromDb(2.0*gain));
                }
                return blendedPower > floorPower && endpointPower > floorPower
                    ? std::clamp(10.0*std::log10(endpointPower/blendedPower), -3.0, 3.0) : 0.0;
            };
            centreHop.blendTrimDb = trim(&Evidence::anchorDb);
            const bool same = std::all_of(centreHop.levels.begin(), centreHop.levels.end(),
                [](const Evidence& e) { return e.regularDb == e.anchorDb; });
            centreHop.regularTrimDb = same ? centreHop.blendTrimDb : trim(&Evidence::regularDb);
        }
    }
    else
    {
        memory[1] = memory[2] = {};
        centreHop.curve.independence = 0.0;
        centreHop.levels[1].anchorDb = centreHop.levels[2].anchorDb = centreHop.levels[0].anchorDb;
        centreHop.levels[1].regularDb = centreHop.levels[2].regularDb = centreHop.levels[0].regularDb;
    }
    if (centre > 0) render(centre - 1);
}

double LoudnessLeveller::Curve::gainFor(double level) const noexcept
{
    return level > target ? down * (target - level)
                          : up * (target - level - gate*std::max(0.0, threshold-level));
}

double LoudnessLeveller::Curve::quietGain(double level, double& blend) const noexcept
{
    if (silence < 0.0 && level <= tuning::quietFloorLufs) { blend = 1.0; return 0.0; }
    const double span = target - threshold;
    const double atThreshold = up * span;
    const double blanket = silence >= 0.0 ? silence * span
        : -silence * std::min(0.0, tuning::quietFloorLufs - level);
    const double quietAtThreshold = silence >= 0.0 ? blanket : -silence * (tuning::quietFloorLufs - threshold);
    const double width = std::clamp(2.0 + 3.0 * (1.0 - (silence < 0.0 ? cutSpeed : liftSpeed))
                                    + 0.12 * std::abs(quietAtThreshold - atThreshold), 2.0, 14.0);
    // At the bottom of the threshold range the temporal slew carries the
    // transition. A negative setting may never lift material below the floor.
    const double available = silence < 0.0 ? std::min(width, threshold - tuning::quietFloorLufs) : width;
    const double x = available > 0.0 ? std::clamp((threshold - level) / available, 0.0, 1.0) : 1.0;
    blend = x*x*(3.0 - 2.0*x);
    return atThreshold + blend * (blanket - atThreshold);
}

double LoudnessLeveller::onsetGainBound(std::int64_t n, int lane, double timbreDb) noexcept
{
    const auto& item = at(n);
    const auto& p = item.curve;
    // A partial first hop or a quiet consonant is weak evidence for a
    // large boost. Look at the imminent onset without averaging it away.
    const auto& level = item.levels[lane];
    double top = level.levelDb, bottom = top, previous = top, peak = level.peak;
    double rise = 0.0;
    int observations = 1;
    for (int d=1; d<=tuning::previewHops; ++d)
    {
        const auto& next = at(n+d).levels[lane];
        if (at(n+d).restart || next.excluded || next.power <= floorPower) break;
        const double step = next.levelDb - previous;
        rise = d == 1 ? step : std::min(rise, step);
        top = std::max(top, next.levelDb);
        bottom = std::min(bottom, next.levelDb);
        peak = std::max(peak, next.peak);
        previous = next.levelDb;
        ++observations;
    }
    const double age = std::min(1.0, memory[lane].activeHops / onsetHops);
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

double LoudnessLeveller::guardGainBound(std::int64_t n, int lane, double freshPower, double timbreDb) noexcept
{
    const auto& p = at(n).curve;
    auto& held = memory[lane].guardPower;
    held = held > floorPower ? held*guardDecay : 0.0;
    if (p.cutSpeed >= 1.0) return std::numeric_limits<double>::infinity();

    // Include the imminent foreground in the gain ramp leading into a level edit.
    // Cycle-synchronous energy avoids triggering on individual crests of steady bass.
    double sum = freshPower;
    int count = 1;
    for (int d = 1; d <= tuning::previewHops; ++d)
    {
        const auto& next = at(n+d);
        const auto& level = next.levels[lane];
        if (next.restart || level.excluded || level.power <= floorPower) break;
        sum += stabilisedPower(level, level.power);
        ++count;
    }
    if (sum <= floorPower) return std::numeric_limits<double>::infinity();
    held = std::max(held, std::max(freshPower, sum/count));
    const double aboveTarget = lufs(held, floorPower) + timbreDb - p.target;
    // Partial Downward deliberately leaves some level above target. Bound only
    // the overshoot beyond that output, and progressively open the bound at faster speeds.
    const double headroom = 2.5 + 4.0*p.cutSpeed*p.cutSpeed / (1.0-p.cutSpeed);
    return headroom - aboveTarget + (1.0-p.down)*std::max(0.0, aboveTarget);
}

void LoudnessLeveller::estimate(std::int64_t n, int lane) noexcept
{
    auto& item = at(n);
    const auto& p = item.curve;
    auto& level = item.levels[lane];
    auto& state = memory[lane];
    double slow = 1.0 - p.cutSpeed;
    if (item.restart)
    {
        state.guardPower = state.silenceMix = state.silenceDb = 0.0;
        state.valid = false;
        state.quietHops = staleHops;
        state.activeHops = 0;
        if (lane == 0) spectral.reset();
    }
    const bool hasEvidence = !level.excluded && level.power > floorPower;
    bool seed = false;
    double confidence = 1.0;
    double liftBound = std::numeric_limits<double>::infinity();
    double desired = state.correctionDb, quietContribution = state.silenceDb;
    double localGain = state.correctionDb;
    double fresh = 0.0, timbreDb = 0.0, quietBlend = 0.0;
    if (hasEvidence)
    {
        fresh = stabilisedPower(level, localPower(n, lane, tuning::pastHops, tuning::previewHops, true));
        slow = 1.0 - (lufs(fresh, floorPower) >= p.target ? p.cutSpeed : p.liftSpeed);
        quietContribution = 0.0;
        seed = !state.valid || state.quietHops >= staleHops;
        state.activeHops = seed ? 1 : std::min(state.activeHops + 1, acquisitionHops);
        confidence = std::min(1.0, static_cast<double>(state.activeHops) / staleHops);
        if (seed) { state.power = fresh; if (lane == 0) spectral.reset(); }
        else
        {
            const double tau = hopSeconds * std::expm1(slow * confidence * std::log1p(tuning::slowMemorySeconds / hopSeconds));
            const double alpha = tau > 0.0 ? response(hopSeconds, tau) : 1.0;
            state.power = (1.0 - alpha) * state.power + alpha * fresh;
        }
        state.quietHops = 0;
        state.valid = true;
        if (lane == 0 && n > 0 && std::abs(level.levelDb - at(n-1).levels[lane].levelDb) > 1.5*tuning::edgeToleranceLu)
            spectral.interrupt();
        // The linked path also measures relative binaural timbre. Independent lanes
        // use their own K-weighted level, including their own gate and onset history.
        timbreDb = lane == 0 ? spectral.observe(item.signal, item.detectorChannels) : 0.0;
        const double freshDb = lufs(fresh, floorPower) + timbreDb;
        localGain = p.gainFor(freshDb);
        desired = p.gainFor(lufs(state.power, floorPower) + timbreDb);
        liftBound = std::max(0.0, localGain + tuning::edgeToleranceLu);

        if (state.activeHops <= onsetHops)
            liftBound = std::min(liftBound, onsetGainBound(n, lane, timbreDb));
        else if (confidence < 1.0)
            liftBound = std::min(liftBound, localGain + slow*confidence*confidence*tuning::edgeToleranceLu);
    }
    else
    {
        if (lane == 0) spectral.interrupt();
        state.quietHops = std::min(state.quietHops + 1, staleHops);
        if (level.peak == 0.0 && state.quietHops >= staleHops) state.valid = false;
        if (level.excluded)
        {
            const double quietLevel = lufs(stabilisedPower(level, localPower(n, lane, 1, 1, false)), floorPower);
            desired = p.quietGain(quietLevel, quietBlend);
            // The knee crossfades the normal threshold boost and the signed silence gain.
            quietContribution = desired - (1.0-quietBlend)*p.up*(p.target-p.threshold);
            if (p.gate < 1.0)
            {
                const double ungated = p.up*(p.target-quietLevel);
                const double dryGain = fromDb(ungated), wetGain = fromDb(desired);
                const double combined = (1.0-p.gate)*dryGain + p.gate*wetGain;
                const double regular = (1.0-p.gate)*dryGain + p.gate*fromDb(desired-quietContribution);
                desired = 20.0*std::log10(combined);
                quietContribution = 20.0*std::log10(combined/regular);
                quietBlend *= p.gate;
            }
        }
        else if (!state.valid) desired = quietContribution = 0.0;
    }

    const double direction = desired != 0.0 ? desired : state.correctionDb;
    slow = 1.0 - (direction < 0.0 ? p.cutSpeed : p.liftSpeed);
    const bool cutting = desired < state.correctionDb;
    const double fastest = cutting ? tuning::fastCutSeconds : tuning::fastLiftSeconds;
    const double slowest = cutting ? tuning::slowCutSeconds : tuning::slowLiftSeconds;
    const double tau = level.excluded ? (0.010 + 0.075 * slow)
                                      * (1.0 + std::min(1.0, std::abs(desired - state.correctionDb) / 48.0))
                                      : fastest * std::pow(slowest / fastest, slow * confidence);
    const double follow = seed ? 1.0 : response(hopSeconds, tau);
    state.silenceMix += follow * (quietBlend - state.silenceMix);
    level.silenceMix = p.gate ? state.silenceMix : 0.0;
    state.correctionDb = seed ? desired : state.correctionDb + follow * (desired - state.correctionDb);
    if (p.gate > 0.0 && !level.excluded)
    {
        const double cap = p.up * (p.target - p.threshold);
        if (p.gate == 1.0) liftBound = std::min(liftBound, cap);
        else if (liftBound > cap)
        {
            const double unrestricted = std::min(liftBound, p.up*(p.target-tuning::estimatorFloorLufs));
            liftBound = unrestricted + p.gate*(cap-unrestricted);
        }
    }
    state.silenceDb += follow * (quietContribution - state.silenceDb);
    const double regular = std::min(state.correctionDb - state.silenceDb, liftBound);
    state.correctionDb = std::min(state.correctionDb, liftBound);
    state.silenceDb = state.correctionDb - regular;
    // Keep the slow contour on small variations. Correct a fraction of large
    // residual errors locally so a slow release cannot magnify a level edit.
    const double difference = localGain - state.correctionDb;
    const double excess = std::max(0.0, std::abs(difference) - 0.5*tuning::edgeToleranceLu);
    const double immediate = hasEvidence ? slow*tuning::slowEdgeShare*std::copysign(excess, difference) : 0.0;
    const double guard = guardGainBound(n, lane, fresh, timbreDb);
    level.anchorDb = std::min({ state.correctionDb + immediate, liftBound, guard });
    level.regularDb = std::min({ regular + immediate, liftBound, guard });
}

void LoudnessLeveller::render(std::int64_t n) noexcept
{
    const auto& item = at(n);
    const auto& next = at(n + 1);
    const int half = hop / 2;
    struct Envelope { std::array<double, 2> gain {}, ratio {}, middleGain {}, lastRatio {}; };
    const auto makeEnvelope = [&](GainPath& path, double Evidence::*anchor, double Hop::*trim)
    {
        const auto boundary = [&](int lane)
        {
            const auto& a = item.levels[lane];
            const auto& b = next.levels[lane];
            if (next.reroute) return a.*anchor;
            const double sum = a.power + b.power;
            double fraction = sum > floorPower ? b.power / sum : 0.5;
            if (a.excluded != b.excluded) fraction = a.excluded ? 1.0 : 0.0;
            return a.*anchor + fraction * (b.*anchor - a.*anchor);
        };
        Envelope env;
        const double linkedEnd = boundary(0);
        if (item.reroute) path.transition = path.lastApplied;
        for (int ch = 0; ch < channels; ++ch)
        {
            const double mix = item.curve.independence;
            const double middle = (1.0-mix)*(item.levels[0].*anchor) + mix*(item.levels[ch+1].*anchor) + (item.*trim);
            const double endMix = next.reroute ? mix : 0.5 * (mix + next.curve.independence);
            const double end = endMix > 0.0 ? (1.0-endMix)*linkedEnd + endMix*boundary(ch+1)
                + (next.reroute ? item.*trim : 0.5*(item.*trim + next.*trim)) : linkedEnd;
            if (n == 0) path.boundaryDb[ch] = middle;
            env.gain[ch] = fromDb(path.boundaryDb[ch]);
            env.ratio[ch] = fromDb((middle-path.boundaryDb[ch])/half);
            env.middleGain[ch] = fromDb(middle);
            env.lastRatio[ch] = fromDb((end-middle)/(hop-half));
            path.boundaryDb[ch] = end;
        }
        return env;
    };
    auto full = makeEnvelope(fullPath, &Evidence::anchorDb, &Hop::blendTrimDb);
    auto regular = makeEnvelope(regularPath, &Evidence::regularDb, &Hop::regularTrimDb);
    if (item.reroute) transitionLeft = automationSamples;
    const double left = item.levels[1].power, right = item.levels[2].power;
    const double leftShare = left+right > floorPower ? left/(left+right) : 0.5;
    const double separate = leftShare*item.levels[1].silenceMix + (1.0-leftShare)*item.levels[2].silenceMix;
    const float silenceMix = static_cast<float>(item.levels[0].silenceMix + item.curve.independence*(separate-item.levels[0].silenceMix));
    for (int i = 0; i < hop; ++i)
    {
        if (i == half)
            for (auto* e : { &full, &regular }) { e->gain = e->middleGain; e->ratio = e->lastRatio; }
        auto s = item.signal[i];
        const double weight = transitionLeft > 0 ? static_cast<double>(transitionLeft--) / automationSamples : 0.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto apply = [&](Envelope& env, GainPath& path)
            {
                const double applied = env.gain[ch] + weight * (path.transition[ch] - env.gain[ch]);
                path.lastApplied[ch] = applied;
                env.gain[ch] *= env.ratio[ch];
                return finiteFloat(item.programme[i][ch] * applied);
            };
            s.audio[ch] = apply(full, fullPath);
            s.history.afterRegularCompression[ch] = apply(regular, regularPath);
        }
        if (channels == 1) s.audio[1] = 0.0f;
        s.history.beforeCompression = item.programme[i];
        s.history.silenceMix = silenceMix;
        ready[i] = s;
    }

}
}
