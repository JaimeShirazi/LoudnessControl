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
    learner.prepare(rate);
    limiter.prepare(rate, channels, std::max(tuning::peakTaps, tile));
    outputMeter.prepare(rate, hop, channels, leveller.weighting());
    dryDelay.resize(static_cast<std::size_t>(leveller.latency() + limiter.latency()));
    emergencyDecay = std::exp(-1.0 / (rate * tuning::emergencyReleaseSeconds));
    reserve = fromDb(-tuning::peakReserveDb);
    fadeSamples = std::max(1, static_cast<int>(std::lround(rate * tuning::bypassFadeSeconds)));
    reset();
}

void AudioEngine::reset() noexcept
{
    leveller.reset();
    learner.restartWindow();
    limiter.reset();
    std::fill(dryDelay.begin(), dryDelay.end(), Stereo {});
    delayPos = 0;
    clock = 0;
    firstHistoryClock = static_cast<unsigned>(getLatencySamples());
    outputMeter.reset();
    recentPeak = {};
    emergencyGain.fill(1.0);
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
                          const parameters::Values& p, HistoryQueue& history, bool bypassed,
                          const float* const* sidechain, int sidechainChannels, DspVersion version,
                          std::uint16_t learningSession, std::optional<float> targetOffset) noexcept
{
    if (dryDelay.empty() || channelCount != channels || samples <= 0) return;
    if (!supports(version)) version = latestDspVersion;
    if (activeVersion != version)
    {
        activeVersion = version;
        reset();
        history.beginStream();
    }
    switch (version)
    {
        case DspVersion::v1_0:
            processVersion<DspVersion::v1_0>(audio, samples, p, history, bypassed, sidechain, sidechainChannels, learningSession, targetOffset);
            break;
        case DspVersion::none: break;
    }
}

template <DspVersion version>
void AudioEngine::processVersion(float* const* audio, int samples, const parameters::Values& p,
                                 HistoryQueue& history, bool bypassed,
                                 const float* const* sidechain, int sidechainChannels,
                                 std::uint16_t learningSession, std::optional<float> targetOffset) noexcept
{
    const int keys = p.sidechain && sidechain != nullptr && (sidechainChannels == 1 || sidechainChannels == 2)
                   ? sidechainChannels : 0;
    const auto playback = history.playback();
    const bool captureHistory = history.isHistoryEnabled();
    const auto latency = static_cast<unsigned>(getLatencySamples());
    limiter.beginBlock(samples);
    auto& spectrum = history.spectrum();
    auto& imaging = history.imaging();
    const bool showSpectrum = spectrum.isListening();
    const bool showImaging = channels == 2 && imaging.isListening();
    const auto stream = showSpectrum || showImaging ? history.currentStream() : 0;
    leveller.setSpectrumQueue(showSpectrum ? &spectrum : nullptr, showSpectrum ? stream : 0);
    if (channels == 2)
        leveller.setImagingQueue(showImaging ? &imaging : nullptr, showImaging ? stream : 0);
    leveller.setDetectorChannels(keys, firstBlock);
    if (learningSession != 0)
    {
        if (learner.sessionId() != learningSession)
            learner.begin(learningSession, firstBlock ? p.pregain : leveller.getPregainDb());
        if (targetOffset) learner.followTargetOffset(*targetOffset);
        auto preview = p;
        preview.pregain = learner.previewDb();
        leveller.setParameters(preview, firstBlock, captureHistory);
    }
    else leveller.setParameters(p, firstBlock, captureHistory);
    const bool canRelyOnDownward = !bypassed && keys == 0;
    bypass.set(bypassed ? 1.0 : 0.0, fadeSamples, firstBlock);
    wetMix.set(std::clamp(static_cast<double>(p.wetMix) * 0.01, 0.0, 1.0), fadeSamples, firstBlock);
    limiterMix.set(std::clamp(static_cast<double>(p.limiterAmount), 0.0, 1.0), fadeSamples, firstBlock);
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

        Stereo key {};
        for (int ch = 0; ch < keys; ++ch)
            key[ch] = std::isfinite(sidechain[ch][i]) ? sidechain[ch][i] : 0.0f;
        const auto limited = limiter.push(leveller.push(input, key));
        if (learningSession != 0 && learner.push(input, channels, leveller.weighting(), p, canRelyOnDownward))
            leveller.setPregain(learner.previewDb(), learner.rampSamples());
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
            const double allowed = !bypassed && p.limiterAmount > 0.0f && recentPeak[ch] > guardedCeiling
                                 ? guardedCeiling / recentPeak[ch] : 1.0;
            emergencyGain[ch] = std::min(allowed, 1.0 - (1.0 - emergencyGain[ch])*emergencyDecay);
            if (allowed == 1.0 && 1.0 - emergencyGain[ch] < 1.0e-12) emergencyGain[ch] = 1.0;
        }
        const double shared = std::min(emergencyGain[0], emergencyGain[1]);
        const double dryAmount = 1.0 - wetMix.next();
        const double wetShare = (1.0-dryAmount)*(1.0-mix);
        const double limitAmount = limiterMix.next();
        const double monitor = deltaMix.next();
        Stereo programmeOutput {};
        double limiterGain = 1.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const double guard = (1.0-limited.independence)*shared + limited.independence*emergencyGain[ch];
            const double gain = bypassed ? mix + (1.0 - mix)*guard : guard;
            const double unlimited = (1.0-mix)*limited.before[ch] + mix*dry[ch];
            const double programme = (1.0-limitAmount)*unlimited + limitAmount*wet[ch]*gain;
            if (dryAmount == 1.0) audio[ch][i] = dry[ch];
            else audio[ch][i] = finiteFloat((1.0-dryAmount)*programme + dryAmount*dry[ch]);

            // Weight attenuation by the audible wet contribution. Spectral EQ
            // can change phase; dry/wet cancellation alone is not limiter activity.
            const double dryRef = std::abs(dry[ch]), before = std::abs(limited.before[ch]);
            const double reference = (1.0-dryAmount)*((1.0-mix)*before + mix*dryRef) + dryAmount*dryRef;
            const double limitedLevel = ((1.0-mix)*std::abs(limited.audio[ch]) + mix*dryRef)*gain;
            const double actual = (1.0-limitAmount)*reference
                                  + limitAmount*((1.0-dryAmount)*limitedLevel + dryAmount*dryRef);
            if (actual < limiterGain * reference) limiterGain = actual / reference;

            programmeOutput[ch] = audio[ch][i];
            if (monitor > 0.0)
            {
                // Match the output's mix using only the input trim from the delayed sample.
                const double trimmed = finiteFloat(dry[ch] * limited.history.inputTrim);
                const float deltaReference = finiteFloat(dry[ch] + wetShare*(trimmed - dry[ch]));
                audio[ch][i] = finiteFloat(programmeOutput[ch] - monitor*deltaReference);
            }
        }
        if (captureHistory && clock >= firstHistoryClock)
            outputMeter.push(dry, limited.history.beforeCompression, limited.before, programmeOutput,
                             wetShare, limited.history, limiterGain, monitor > 0.0, clock-latency, history, playback);
        ++clock;
    }
}
}
