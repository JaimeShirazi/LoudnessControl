#include "AudioEngine.h"

namespace loudness::dsp
{
void AudioEngine::prepare(double rate, int /*maximumBlockSize*/, int channelCount)
{
    if (!std::isfinite(rate) || rate < 4000.0 || (channelCount != 1 && channelCount != 2))
    {
        releaseResources();
        return;
    }
    channels = channelCount;
    const int tile = std::max(1, static_cast<int>(std::lround(rate * tuning::tileSeconds)));
    const int hop = 2 * std::max(1, static_cast<int>(std::lround(rate * tuning::controlHopSeconds * 0.5)));
    leveller.prepare(rate, channels, hop);
    limiter.prepare(rate, channels, std::max(tuning::peakTaps, tile));
    // At most one source marker per hop. Include both ring endpoints.
    pending.resize(static_cast<std::size_t>((limiter.latency() + hop-1) / hop + 2));
    dryDelay.resize(static_cast<std::size_t>(leveller.latency() + limiter.latency()));
    emergencyDecay = std::exp(-1.0 / (rate * tuning::emergencyReleaseSeconds));
    reserve = fromDb(-tuning::peakReserveDb);
    fadeSamples = std::max(1, static_cast<int>(std::lround(rate * tuning::bypassFadeSeconds)));
    reset();
}

void AudioEngine::reset() noexcept
{
    leveller.reset();
    limiter.reset();
    std::fill(dryDelay.begin(), dryDelay.end(), Stereo {});
    delayPos = 0;
    frameRead = frameWrite = 0;
    clock = firstHistoryClock = 0;
    transportStopped = false;
    intervalGain = 1.0;
    recentPeak = 0.0;
    emergencyGain = 1.0;
    firstBlock = true;
}

void AudioEngine::releaseResources() noexcept
{
    leveller = {};
    limiter = {};
    std::vector<Stereo>().swap(dryDelay);
    std::vector<TimedFrame>().swap(pending);
    delayPos = channels = 0;
    firstBlock = true;
}

void AudioEngine::process(float* const* audio, int channelCount, int samples,
                          const parameters::Values& p, HistoryQueue& history, bool bypassed,
                          const float* const* sidechain, int sidechainChannels) noexcept
{
    if (dryDelay.empty() || channelCount != channels || samples <= 0) return;
    const int keys = p.sidechain && sidechain != nullptr && (sidechainChannels == 1 || sidechainChannels == 2)
                   ? sidechainChannels : 0;
    limiter.beginBlock(samples);
    leveller.setDetectorChannels(keys, firstBlock);
    leveller.setParameters(p, firstBlock);
    bypass.set(bypassed ? 1.0 : 0.0, fadeSamples, firstBlock);
    dryMix.set(std::clamp(static_cast<double>(p.dryMix) * 0.01, 0.0, 1.0),
               fadeSamples, firstBlock);
    firstBlock = false;

    // A host can engage or lower the limiter after older audio is already in
    // flight. Enforce the new sample ceiling on this very callback as well.
    const double requested = fromDb(p.limiterTarget);
    float ceiling = static_cast<float>(requested);
    if (ceiling > requested) ceiling = std::nextafter(ceiling, 0.0f);
    for (int i = 0; i < samples; ++i)
    {
        Stereo input {};
        for (int ch = 0; ch < channels; ++ch)
            input[ch] = std::isfinite(audio[ch][i]) ? audio[ch][i] : 0.0f;
        const Stereo dry = dryDelay[delayPos];
        dryDelay[delayPos] = input;
        if (++delayPos == getLatencySamples()) delayPos = 0;

        HistorySample marker {};
        marker.time = -1.0;
        Stereo key {};
        for (int ch = 0; ch < keys; ++ch)
            key[ch] = std::isfinite(sidechain[ch][i]) ? sidechain[ch][i] : 0.0f;
        const auto limited = limiter.push(leveller.push(input, marker, key));
        if (marker.time >= 0.0)
        {
            pending[frameWrite] = { clock + static_cast<unsigned>(limiter.latency()), marker };
            if (++frameWrite == pending.size()) frameWrite = 0;
        }
        auto wet = limited.audio;
        const double mix = bypass.next();
        if (mix == 1.0) wet = dry;
        else if (mix > 0.0)
            for (int ch = 0; ch < channels; ++ch)
                wet[ch] = static_cast<float>((1.0 - mix) * wet[ch] + mix * dry[ch]);

        const float peak = std::max(std::abs(wet[0]), std::abs(wet[1]));
        recentPeak = std::max(static_cast<double>(peak), recentPeak * emergencyDecay);
        const double guardedCeiling = ceiling * reserve;
        const double allowed = !bypassed && p.limiterEnabled && recentPeak > guardedCeiling
                             ? guardedCeiling / recentPeak : 1.0;
        emergencyGain = std::min(allowed, 1.0 - (1.0 - emergencyGain) * emergencyDecay);
        if (allowed == 1.0 && 1.0 - emergencyGain < 1.0e-12) emergencyGain = 1.0;
        const double gain = bypassed ? mix + (1.0 - mix) * emergencyGain : emergencyGain;
        // Blend the delay-aligned, unprocessed input after all wet processing,
        // including the emergency limiter guard. Host bypass remains independent.
        const double dryAmount = dryMix.next();
        for (int ch = 0; ch < channels; ++ch)
        {
            if (dryAmount == 1.0) audio[ch][i] = dry[ch];
            else if (dryAmount == 0.0) audio[ch][i] = static_cast<float>(wet[ch] * gain);
            else audio[ch][i] = static_cast<float>((1.0 - dryAmount) * wet[ch] * gain + dryAmount * dry[ch]);
        }

        // Compare the limited and unlimited versions of the SAME dry/wet mix.
        // All three paths are nonnegative gains of one delay-aligned source.
        const double dryPeak = (mix > 0.0 || dryAmount > 0.0)
            ? std::max(std::abs(dry[0]), std::abs(dry[1])) : 0.0;
        const double wetReference = (1.0-mix) * limited.preLimiterPeak + mix * dryPeak;
        const double reference = (1.0 - dryAmount) * wetReference + dryAmount * dryPeak;
        const double actual = (1.0 - dryAmount) * peak * gain + dryAmount * dryPeak;
        if (clock >= firstHistoryClock && actual < intervalGain * reference) intervalGain = actual / reference;
        if (frameRead != frameWrite && pending[frameRead].due == clock)
        {
            auto frame = pending[frameRead].frame;
            if (intervalGain < 1.0 - 2.0*std::numeric_limits<float>::epsilon())
                frame.limiterReductionDb = static_cast<float>(-20.0 * std::log10(std::max(intervalGain, 1.0e-38)));
            // Some hosts keep rendering silent blocks after Stop. Preserve the
            // last visible history while still displaying live monitored input.
            const bool idle = transportStopped && !frame.programmePresent && frame.limiterReductionDb == 0.0f;
            if (idle || (clock >= firstHistoryClock && history.publish(frame))) intervalGain = 1.0;
            if (++frameRead == pending.size()) frameRead = 0;
        }
        ++clock;
    }
}
}
