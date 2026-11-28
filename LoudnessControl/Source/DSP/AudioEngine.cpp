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
    leveller.prepare(rate, channels, 2 * tile);
    limiter.prepare(rate, channels, std::max(tuning::peakTaps, tile));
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
    recentPeak = 0.0;
    emergencyGain = 1.0;
    firstBlock = true;
}

void AudioEngine::releaseResources() noexcept
{
    leveller = {};
    limiter = {};
    std::vector<Stereo>().swap(dryDelay);
    delayPos = channels = 0;
    firstBlock = true;
}

void AudioEngine::process(float* const* audio, int channelCount, int samples,
                          const parameters::Values& p, HistoryQueue& history, bool bypassed) noexcept
{
    if (dryDelay.empty() || channelCount != channels || samples <= 0) return;
    leveller.setParameters(p, firstBlock);
    bypass.set(bypassed ? 1.0 : 0.0, fadeSamples, firstBlock);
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

        auto wet = limiter.push(leveller.push(input, history));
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
        for (int ch = 0; ch < channels; ++ch) audio[ch][i] = static_cast<float>(wet[ch] * gain);
    }
}
}
