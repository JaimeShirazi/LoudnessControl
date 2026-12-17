/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <string_view>

namespace
{
constexpr auto& sidechainSpec = loudness::parameters::spec(loudness::parameters::ToggleId::sidechain);

constexpr struct { std::string_view id; float value; } parameterDefaults[] {
    #include <LoudnessControlParameterDefaults.inc>
};

constexpr float parameterDefault(std::string_view id, float fallback, float minimum, float maximum) noexcept
{
    for (const auto& entry : parameterDefaults)
        if (entry.id == id) return std::clamp(entry.value, minimum, maximum);
    return fallback;
}

constexpr float parameterDefault(const loudness::parameters::DialSpec& spec) noexcept
{
    return parameterDefault(spec.id, spec.defaultValue, spec.minimum, spec.maximum);
}

constexpr float originalToggleDefault(const loudness::parameters::ToggleSpec& spec) noexcept
{
    return spec.defaultValue ? (spec.isPercent ? 100.0f : 1.0f) : 0.0f;
}

constexpr float parameterDefault(const loudness::parameters::ToggleSpec& spec) noexcept
{
    return parameterDefault(spec.id, originalToggleDefault(spec), 0.0f, spec.isPercent ? 100.0f : 1.0f);
}

std::unique_ptr<juce::RangedAudioParameter> makeSpeedParameter(const loudness::parameters::SpeedSpec& spec)
{
    using namespace loudness::parameters;
    const juce::ParameterID id { spec.id, 5 };
    if (!spec.isPercent)
        return std::make_unique<juce::AudioParameterBool>(id, loudness::ui::tr(spec.nameKey),
            parameterDefault(spec.id, defaultSpeedLane(spec), 0.0f, 1.0f) >= 0.5f);
    // Unassigned lanes inherit the current shared speed, also during headless automation.
    const auto attributes = juce::AudioParameterFloatAttributes().withLabel(loudness::ui::trUnit("%"))
        .withStringFromValueFunction([](float v, int) { return v < 0.0f ? loudness::ui::tr(loudness::ui::text::shared) : juce::String(v, 2); })
        .withValueFromStringFunction([](const juce::String& text)
        {
            // A host may return display text saved under another UI language.
            const auto value = text.trim();
            if (!value.containsOnly("0123456789-+. "))
                for (const auto& language : loudness::ui::languageOptions())
                    if (value.equalsIgnoreCase(loudness::ui::tr(loudness::ui::text::shared, language.id)))
                        return sharedSpeedLane;
            return text.getFloatValue();
        });
    return std::make_unique<juce::AudioParameterFloat>(id, loudness::ui::tr(spec.nameKey),
        juce::NormalisableRange<float> { sharedSpeedLane, maxDirectionalSpeed },
        parameterDefault(spec.id, defaultSpeedLane(spec), sharedSpeedLane, maxDirectionalSpeed), attributes);
}

juce::ValueTree toggleState(const loudness::parameters::ToggleSpec& spec, bool enabled)
{
    juce::ValueTree node("PARAM");
    node.setProperty("id", spec.id, nullptr);
    node.setProperty("value", enabled ? 1.0f : 0.0f, nullptr);
    return node;
}

void commitParameter(juce::RangedAudioParameter& parameter, float plainValue)
{
    const float value = parameter.convertTo0to1(plainValue);
    if (parameter.getValue() == value) return;
    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(value);
    parameter.endChangeGesture();
}
}

//==============================================================================
LoudnessControlAudioProcessor::LoudnessControlAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  (loudness::ui::tr(loudness::ui::text::input),  juce::AudioChannelSet::stereo(), true)
                       .withInput  (loudness::ui::tr(loudness::ui::text::sidechain), juce::AudioChannelSet::stereo(), false)
                      #endif
                       .withOutput (loudness::ui::tr(loudness::ui::text::output), juce::AudioChannelSet::stereo(), true)
                     #endif
                       ),
#else
     :
#endif
       parameters (*this, nullptr, "LoudnessControlParameters", createParameterLayout(wrapperType != wrapperType_AudioUnitv3))
{
    // AUv3 cannot guarantee stable host parameter indices when adding a lane.
    // Keep the original tree exposed to the host and store the latch in state.
    if (wrapperType == wrapperType_AudioUnitv3)
        editorOnlySidechain = std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { sidechainSpec.id, sidechainSpec.versionHint },
            loudness::ui::tr(sidechainSpec.nameKey), parameterDefault(sidechainSpec) >= 0.5f);
    for (std::size_t i = 0; i < speedParameters.size(); ++i)
    {
        const auto& spec = loudness::parameters::speedControls[i];
        if (wrapperType == wrapperType_AudioUnitv3) privateSpeed[i] = makeSpeedParameter(spec);
        speedParameters[i] = privateSpeed[i] ? privateSpeed[i].get() : parameters.getParameter(spec.id);
        jassert(speedParameters[i] != nullptr);
    }
    for (std::size_t i = 0; i < rawDials.size(); ++i)
        rawDials[i] = parameters.getRawParameterValue(loudness::parameters::dials[i].id);
    for (std::size_t i = 0; i < rawToggles.size(); ++i)
        rawToggles[i] = parameters.getRawParameterValue(loudness::parameters::toggles[i].id);
}

LoudnessControlAudioProcessor::~LoudnessControlAudioProcessor()
{
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout LoudnessControlAudioProcessor::createParameterLayout(bool publishOptionalToggles)
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    // Append the new generation after ALL existing lanes, including toggles.
    // Keep the original order and version hints for both wrapper layouts.
    for (const bool newGeneration : { false, true })
    {
        for (const auto& spec : loudness::parameters::dials)
        {
            if ((spec.versionHint >= 3) != newGeneration) continue;
            layout.add(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { spec.id, spec.versionHint }, loudness::ui::tr(spec.nameKey),
                juce::NormalisableRange<float> { spec.minimum, spec.maximum, 0.0f },
                parameterDefault(spec),
                juce::AudioParameterFloatAttributes().withLabel(loudness::ui::trUnit(spec.units))));
        }
        for (const auto& spec : loudness::parameters::toggles)
        {
            if ((spec.versionHint >= 3) != newGeneration) continue;
            if (!publishOptionalToggles && &spec == &sidechainSpec) continue;
            if (spec.isPercent)
            {
                layout.add(std::make_unique<juce::AudioParameterFloat>(
                    juce::ParameterID { spec.id, spec.versionHint }, loudness::ui::tr(spec.nameKey),
                    juce::NormalisableRange<float> { 0.0f, 100.0f },
                    parameterDefault(spec), juce::AudioParameterFloatAttributes().withLabel(loudness::ui::trUnit("%"))));
                continue;
            }
            layout.add(std::make_unique<juce::AudioParameterBool>(
                juce::ParameterID { spec.id, spec.versionHint },
                loudness::ui::tr(spec.nameKey), parameterDefault(spec) >= 0.5f));
        }
    }
    if (publishOptionalToggles)
        for (const auto& spec : loudness::parameters::speedControls) layout.add(makeSpeedParameter(spec));
    return layout;
}

loudness::parameters::Values LoudnessControlAudioProcessor::getParameterValues() const noexcept
{
    using namespace loudness::parameters;
    const auto dial = [this](DialId id) noexcept
    {
        return rawDials[static_cast<std::size_t>(id)]->load(std::memory_order_relaxed);
    };
    const auto toggle = [this](ToggleId id) noexcept
    {
        if (id == ToggleId::sidechain && editorOnlySidechain) return editorOnlySidechain->get() ? 1.0f : 0.0f;
        const float value = rawToggles[static_cast<std::size_t>(id)]->load(std::memory_order_relaxed);
        return spec(id).isPercent ? 0.01f*value : value;
    };
    const auto lane = [this](SpeedId id)
    {
        auto& p = *speedParameters[static_cast<std::size_t>(id)];
        return p.convertFrom0to1(p.getValue());
    };
    return resolveValues(dial, toggle, lane, isDeltaMonitoringEnabled());
}

void LoudnessControlAudioProcessor::setPregainLearningEnabled(bool enabled)
{
    auto state = pregainLearning.load();
    if (state.enabled == enabled) return;

    dismissSilenceSuggestion();
    if (enabled)
    {
        if (++state.session == 0) ++state.session;
        state.anchor = state.preview = unmeasured;
        state.silence = loudness::dsp::SilenceLearner::noThreshold;
        learningTargetOffset.store({ 0.0f, state.session });
    }
    else if (state.anchor != unmeasured)
    {
        using namespace loudness::parameters;
        auto& parameter = *parameters.getParameter(spec(DialId::pregain).id);
        const auto target = rawDials[static_cast<std::size_t>(DialId::target)]->load(std::memory_order_relaxed);
        const float anchor = state.anchor * 0.01f;
        const float learned = loudness::dsp::PregainLearner::recommendation(target, anchor);
        commitParameter(parameter, learned);

        const bool externalDetector = getParameterValues().sidechain && getChannelCountOfBus(true, 1) > 0;
        if (!externalDetector && state.silence != loudness::dsp::SilenceLearner::noThreshold)
        {
            const float floor = spec(DialId::silence).minimum;
            const float cutoff = std::ceil(static_cast<float>(state.silence) + learned);
            const float supported = std::max(floor, cutoff);
            if (supported - cutoff <= 4.0f && supported <= std::min(target, anchor + learned) - 12.0f)
                silenceSuggestion.store(supported);
        }
    }
    // Publish the off state after writing the parameter, so the next audio
    // block switches straight from the preview to the committed gain.
    state.enabled = enabled;
    pregainLearning.store(state);
}

void LoudnessControlAudioProcessor::offsetLearningTarget(float delta) noexcept
{
    if (!isPregainLearningEnabled()) return;
    auto offset = learningTargetOffset.load();
    offset.db += delta;
    learningTargetOffset.store(offset);
}

std::optional<double> LoudnessControlAudioProcessor::getPregainLearningPreview() const noexcept
{
    const auto state = pregainLearning.load();
    if (state.enabled && state.preview != unmeasured) return state.preview * 0.01;
    return {};
}

std::optional<float> LoudnessControlAudioProcessor::getSilenceSuggestion() const noexcept
{
    const float value = silenceSuggestion.load();
    if (std::isfinite(value)) return value;
    return {};
}

void LoudnessControlAudioProcessor::acceptSilenceSuggestion()
{
    const float cutoff = silenceSuggestion.exchange(noSuggestion);
    if (!std::isfinite(cutoff)) return;

    using namespace loudness::parameters;
    if (getParameterValues().sidechain && getChannelCountOfBus(true, 1) > 0) return;
    commitParameter(*parameters.getParameter(spec(DialId::silence).id), cutoff);
    commitParameter(*parameters.getParameter(spec(ToggleId::silenceEnabled).id), 100.0f);
}

const juce::String LoudnessControlAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool LoudnessControlAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool LoudnessControlAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool LoudnessControlAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double LoudnessControlAudioProcessor::getTailLengthSeconds() const
{
    const double rate = getSampleRate();
    return rate > 0.0 ? getLatencySamples() / rate : 0.0;
}

int LoudnessControlAudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int LoudnessControlAudioProcessor::getCurrentProgram()
{
    return 0;
}

void LoudnessControlAudioProcessor::setCurrentProgram (int index)
{
}

const juce::String LoudnessControlAudioProcessor::getProgramName (int index)
{
    return {};
}

void LoudnessControlAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
}

//==============================================================================
void LoudnessControlAudioProcessor::numChannelsChanged()
{
    monoOutput.store(getMainBusNumOutputChannels() == 1, std::memory_order_relaxed);
}

void LoudnessControlAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    transportPlaying = havePosition = false;
    engine.prepare(sampleRate, samplesPerBlock, getMainBusNumOutputChannels());
    if (sampleRate > 0.0) historyQueue.setSampleRate(static_cast<unsigned>(std::lround(sampleRate)));
    historyQueue.setPlayback(loudness::dsp::Playback::unknown);
    historyQueue.beginStream();
    setLatencySamples(engine.getLatencySamples());
}

void LoudnessControlAudioProcessor::releaseResources()
{
    engine.releaseResources();
    historyQueue.setPlayback(loudness::dsp::Playback::stopped);
}

void LoudnessControlAudioProcessor::reset()
{
    transportPlaying = havePosition = false;
    engine.reset();
    historyQueue.beginStream();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool LoudnessControlAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    // Some plugin hosts, such as certain GarageBand versions, will only
    // load plugins that support stereo bus layouts.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    // This checks if the input layout matches the output layout
   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto& key = layouts.inputBuses[1];
        if (!key.isDisabled() && key != juce::AudioChannelSet::mono() && key != juce::AudioChannelSet::stereo())
            return false;
    }
   #endif

    return true;
  #endif
}
#endif

void LoudnessControlAudioProcessor::updateTransport(int blockSamples) noexcept
{
    if (blockSamples <= 0) return;
    auto* head = getPlayHead();
    const auto position = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    using loudness::dsp::Playback;
    historyQueue.setPlayback(isNonRealtime() || (position && position->getIsPlaying()) ? Playback::playing
                            : position ? Playback::stopped : Playback::unknown);
    if (!position) return;
    const bool playing = position->getIsPlaying();
    const auto start = position->getTimeInSamples();
    // Hosts may keep calling with silence while stopped, or suspend calls
    // entirely. Ignore a fixed placeholder sample position used by some hosts.
    const bool jumped = start && havePosition && *start != previousStart
                     && std::abs(static_cast<double>(*start) - previousStart - previousLength) > 1.0;
    if (playing && (!transportPlaying || jumped))
    {
        engine.playbackStarted();
        historyQueue.beginStream();
        engine.discardHistoryBeforeNow();
    }
    transportPlaying = playing;
    havePosition = static_cast<bool>(start);
    if (start) previousStart = *start;
    previousLength = blockSamples;
}

void LoudnessControlAudioProcessor::processAudio(juce::AudioBuffer<float>& buffer, bool bypassed)
{
   #if LOUDNESS_PROFILE
    loudness::dsp::profile::CallbackScope capture(historyQueue.timings, buffer.getNumSamples(), getSampleRate());
   #endif
    juce::ScopedNoDenormals noDenormals;
    updateTransport(buffer.getNumSamples());
    auto learning = pregainLearning.load();
    const auto manualOffset = learning.enabled ? learningTargetOffset.load() : LearningTargetOffset {};
    const auto values = getParameterValues();
    auto main = getBusBuffer(buffer, false, 0);
    for (int ch = getMainBusNumInputChannels(); ch < main.getNumChannels(); ++ch)
        main.clear(ch, 0, main.getNumSamples());

    const float* key[2] {};
    int count = values.sidechain ? getChannelCountOfBus(true, 1) : 0;
    if (count > 0 && count <= 2)
    {
        const int first = getChannelIndexInProcessBlockBuffer(true, 1, 0);
        if (first >= 0 && first + count <= buffer.getNumChannels())
            for (int ch = 0; ch < count; ++ch) key[ch] = buffer.getReadPointer(first + ch);
        else
            count = 0;
    }
    engine.process(main.getArrayOfWritePointers(), main.getNumChannels(), main.getNumSamples(),
                   values, historyQueue, bypassed, key, count, dspVersions.get().current,
                   learning.enabled ? learning.session : 0,
                   manualOffset.session == learning.session ? std::optional<float>{ manualOffset.db } : std::nullopt);

    const auto& learner = engine.getPregainLearner();
    if (learning.enabled && learning.session == learner.sessionId())
    {
        auto progress = learning;
        const float anchor = learner.anchorLufs();
        if (std::isfinite(anchor))
            progress.anchor = static_cast<std::int16_t>(std::lround(100.0f * std::clamp(anchor, -100.0f, 100.0f)));
        progress.preview = static_cast<std::int16_t>(std::lround(100.0f * learner.previewDb()));
        progress.silence = learner.rawSilenceThreshold();
        // A block already in flight must not publish into a newer session.
        if (progress.anchor != learning.anchor || progress.preview != learning.preview || progress.silence != learning.silence)
            pregainLearning.compare_exchange_strong(learning, progress);
    }
}

void LoudnessControlAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processAudio(buffer, false);
}

void LoudnessControlAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processAudio(buffer, true);
}

//==============================================================================
bool LoudnessControlAudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* LoudnessControlAudioProcessor::createEditor()
{
    return new LoudnessControlAudioProcessorEditor(*this);
}

//==============================================================================
void LoudnessControlAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    state.setProperty("dspVersion", static_cast<int>(loudness::dsp::versionId(dspVersions.get().current)), nullptr);
    if (editorOnlySidechain) state.appendChild(toggleState(sidechainSpec, editorOnlySidechain->get()), nullptr);
    state.setProperty("continuousControls", 1, nullptr);
    for (std::size_t i = 0; i < privateSpeed.size(); ++i)
        if (auto* p = privateSpeed[i].get())
        {
            juce::ValueTree node("PARAM");
            node.setProperty("id", loudness::parameters::speedControls[i].id, nullptr);
            node.setProperty("value", p->convertFrom0to1(p->getValue()), nullptr);
            state.appendChild(node, nullptr);
        }
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void LoudnessControlAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType().toString()))
            restoreState(juce::ValueTree::fromXml(*xml), false);
}

juce::String LoudnessControlAudioProcessor::capturePreset()
{
    juce::MemoryBlock state;
    getStateInformation(state);
    if (auto xml = getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())))
    {
        xml->removeAttribute("dspVersion");
        xml->setAttribute("presetSchema", 1);
        return xml->toString();
    }
    return {};
}

bool LoudnessControlAudioProcessor::applyPreset(const juce::String& text)
{
    auto xml = juce::parseXML(text);
    if (!xml || !xml->hasTagName(parameters.state.getType().toString())) return false;
    restoreState(juce::ValueTree::fromXml(*xml), true);
    return true;
}

void LoudnessControlAudioProcessor::restoreState(juce::ValueTree saved, bool preset)
{
    using namespace loudness::parameters;
    saved.removeProperty("presetSchema", nullptr);
    if (preset) saved.removeProperty("dspVersion", nullptr);

    // Migrate old IDs before interpreting control values or filling missing parameters.
    constexpr struct { const char* oldId; const char* id; } renamedControls[] {
        { "stereoIndependence", spec(DialId::spatialBalance).id },
        { "spectralIndependence", spec(DialId::tonalBalance).id },
        { "bandwidthExtension", spec(ToggleId::tonalExpansion).id }
    };
    for (const auto& [oldId, id] : renamedControls)
        for (auto child = saved.getChildWithProperty("id", oldId); child.isValid();
             child = saved.getChildWithProperty("id", oldId))
        {
            if (saved.getChildWithProperty("id", id).isValid())
                saved.removeChild(child, nullptr);
            else
                child.setProperty("id", id, nullptr);
        }

    if (!saved.hasProperty("continuousControls"))
        for (const auto& spec : toggles)
            if (spec.isPercent)
            {
                auto child = saved.getChildWithProperty("id", spec.id);
                if (child.isValid())
                    child.setProperty("value", static_cast<float>(child.getProperty("value")) >= 0.5f ? 100.0f : 0.0f, nullptr);
            }
    const auto& wet = loudness::parameters::spec(loudness::parameters::DialId::wetMix);
    if (auto dry = saved.getChildWithProperty("id", "dryMix"); dry.isValid())
    {
        if (!saved.getChildWithProperty("id", wet.id).isValid())
        {
            dry.setProperty("id", wet.id, nullptr);
            dry.setProperty("value", 100.0f-static_cast<float>(dry.getProperty("value")), nullptr);
        }
        else saved.removeChild(dry, nullptr);
    }
    // Fill missing lanes without retaining values from another session.
    const auto ensureDefault = [&saved](const auto& control, float defaultValue)
    {
        if (saved.getChildWithProperty("id", control.id).isValid()) return;
        juce::ValueTree node("PARAM");
        node.setProperty("id", control.id, nullptr);
        node.setProperty("value", defaultValue, nullptr);
        saved.appendChild(node, nullptr);
    };
    // Sessions saved before the separate Silence controls used linked Upward gain.
    for (const auto& control : dials)
    {
        if (!preset && control.versionHint < 3) continue;
        const auto legacyDefault = &control == &spec(DialId::silenceCompress) ? 50.0f : control.defaultValue;
        ensureDefault(control, preset ? parameterDefault(control) : legacyDefault);
    }
    for (const auto& control : toggles)
    {
        if (!preset && control.versionHint < 3 && !control.isPercent && &control != &sidechainSpec) continue;
        const auto legacyDefault = &control == &spec(ToggleId::silenceCompressLinked) ? 1.0f : originalToggleDefault(control);
        ensureDefault(control, preset ? parameterDefault(control) : legacyDefault);
    }
    saved.setProperty("continuousControls", 1, nullptr);
    const auto restorePrivateToggle = [&saved, preset](const auto& spec, auto* parameter)
    {
        if (parameter == nullptr) return;
        auto child = saved.getChildWithProperty("id", spec.id);
        const auto fallback = preset ? parameterDefault(spec) : originalToggleDefault(spec);
        *parameter = static_cast<float>(child.getProperty("value", fallback)) >= 0.5f;
        saved.removeChild(child, nullptr);
    };
    restorePrivateToggle(sidechainSpec, editorOnlySidechain.get());
    for (std::size_t i = 0; i < speedParameters.size(); ++i)
    {
        auto& p = *speedParameters[i];
        const auto& control = speedControls[i];
        auto child = saved.getChildWithProperty("id", control.id);
        if (!child.isValid())
        {
            child = juce::ValueTree("PARAM");
            child.setProperty("id", control.id, nullptr);
            const auto fallback = preset ? p.convertFrom0to1(p.getDefaultValue()) : defaultSpeedLane(control);
            child.setProperty("value", fallback, nullptr);
            saved.appendChild(child, nullptr);
        }
        if (privateSpeed[i])
        {
            p.setValueNotifyingHost(p.convertTo0to1(static_cast<float>(child.getProperty("value"))));
            saved.removeChild(child, nullptr);
        }
    }
    parameters.replaceState(saved);
    dismissSilenceSuggestion();
    if (!preset)
    {
        using namespace loudness::dsp;
        const int version = saved.getProperty("dspVersion", static_cast<int>(versionId(unversionedDspVersion)));
        dspVersions.restore(version > 0 && version <= 0xffff ? static_cast<DspVersion>(version) : latestDspVersion);
    }
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LoudnessControlAudioProcessor();
}
