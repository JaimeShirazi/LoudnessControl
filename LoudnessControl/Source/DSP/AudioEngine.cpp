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
    recentPeak = {};
    emergencyGain.fill(1.0);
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
    deltaMix.set(p.deltaMonitoring && !bypassed ? 1.0 : 0.0, fadeSamples, firstBlock);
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

        const double guardedCeiling = ceiling * reserve;
        for (int ch = 0; ch < channels; ++ch)
        {
            recentPeak[ch] = std::max(static_cast<double>(std::abs(wet[ch])), recentPeak[ch]*emergencyDecay);
            const double allowed = !bypassed && p.limiterEnabled && recentPeak[ch] > guardedCeiling
                                 ? guardedCeiling / recentPeak[ch] : 1.0;
            emergencyGain[ch] = std::min(allowed, 1.0 - (1.0 - emergencyGain[ch])*emergencyDecay);
            if (allowed == 1.0 && 1.0 - emergencyGain[ch] < 1.0e-12) emergencyGain[ch] = 1.0;
        }
        const double shared = std::min(emergencyGain[0], emergencyGain[1]);
        const double dryAmount = dryMix.next();
        const double monitor = deltaMix.next();
        for (int ch = 0; ch < channels; ++ch)
        {
            const double guard = (1.0-limited.independence)*shared + limited.independence*emergencyGain[ch];
            const double gain = bypassed ? mix + (1.0 - mix)*guard : guard;
            if (dryAmount == 1.0) audio[ch][i] = dry[ch];
            else if (dryAmount == 0.0) audio[ch][i] = static_cast<float>(wet[ch] * gain);
            else audio[ch][i] = static_cast<float>((1.0 - dryAmount)*wet[ch]*gain + dryAmount*dry[ch]);

            // Weight attenuation by the audible wet contribution. Spectral EQ
            // can change phase; dry/wet cancellation alone is not limiter activity.
            const double dryRef = std::abs(dry[ch]), before = std::abs(limited.before[ch]);
            const double reference = (1.0-dryAmount)*((1.0-mix)*before + mix*dryRef) + dryAmount*dryRef;
            const double actual = (1.0-dryAmount)*((1.0-mix)*std::abs(limited.audio[ch]) + mix*dryRef)*gain + dryAmount*dryRef;
            if (clock >= firstHistoryClock && actual < intervalGain * reference) intervalGain = actual / reference;

            // The residual includes the whole signal path and final mix. Keep
            // monitoring downstream of both dynamics detection and programme meters.
            if (monitor > 0.0) audio[ch][i] = finiteFloat(audio[ch][i] - monitor*dry[ch]);
        }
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
