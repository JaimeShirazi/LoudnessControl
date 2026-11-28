/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
LoudnessControlAudioProcessor::LoudnessControlAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       ),
#else
     :
#endif
       parameters (*this, nullptr, "LoudnessControlParameters", createParameterLayout())
{
    for (std::size_t i = 0; i < rawDials.size(); ++i)
        rawDials[i] = parameters.getRawParameterValue(loudness::parameters::dials[i].id);
    for (std::size_t i = 0; i < rawToggles.size(); ++i)
        rawToggles[i] = parameters.getRawParameterValue(loudness::parameters::toggles[i].id);
}

LoudnessControlAudioProcessor::~LoudnessControlAudioProcessor()
{
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout LoudnessControlAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& spec : loudness::parameters::dials)
    {
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { spec.id, 1 }, spec.name,
            juce::NormalisableRange<float> { spec.minimum, spec.maximum, 0.0f },
            spec.defaultValue,
            juce::AudioParameterFloatAttributes().withLabel(spec.units)));
    }
    for (const auto& spec : loudness::parameters::toggles)
        layout.add(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { spec.id, 1 }, spec.name, spec.defaultValue));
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
        return rawToggles[static_cast<std::size_t>(id)]->load(std::memory_order_relaxed) >= 0.5f;
    };
    const auto target = dial(DialId::target);
    const auto speed = dial(DialId::speed);
    const auto linked = toggle(ToggleId::limiterSpeedLinked);
    return { target, speed, dial(DialId::downward), dial(DialId::upward),
             effectiveSilence(dial(DialId::silence), target), dial(DialId::pregain),
             dial(DialId::limiterTarget), effectiveLimiterSpeed(dial(DialId::limiterSpeed), speed, linked),
             toggle(ToggleId::silenceEnabled), toggle(ToggleId::limiterEnabled), linked };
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
void LoudnessControlAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    transportPlaying = havePosition = false;
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    historyQueue.beginStream();
    setLatencySamples(engine.getLatencySamples());
}

void LoudnessControlAudioProcessor::releaseResources()
{
    engine.releaseResources();
    historyQueue.beginStream();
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
   #endif

    return true;
  #endif
}
#endif

void LoudnessControlAudioProcessor::updateTransport(int blockSamples) noexcept
{
    if (blockSamples <= 0) return;
    auto* head = getPlayHead();
    if (head == nullptr) return;
    const auto position = head->getPosition();
    if (!position) return;
    const bool playing = position->getIsPlaying();
    const auto start = position->getTimeInSamples();
    // Hosts may keep calling with silence while stopped, or suspend calls
    // entirely. Ignore a fixed placeholder sample position used by some hosts.
    const bool jumped = start && havePosition && *start != previousStart
                     && std::abs(static_cast<double>(*start) - previousStart - previousLength) > 1.0;
    if (playing && (!transportPlaying || jumped)) engine.playbackStarted();
    transportPlaying = playing;
    havePosition = static_cast<bool>(start);
    if (start) previousStart = *start;
    previousLength = blockSamples;
}

void LoudnessControlAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // In case we have more outputs than inputs, this code clears any output
    // channels that didn't contain input data, (because these aren't
    // guaranteed to be empty - they may contain garbage).
    // This is here to avoid people getting screaming feedback
    // when they first compile a plugin, but obviously you don't need to keep
    // this code if your algorithm always overwrites all the output channels.
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    juce::ignoreUnused(midiMessages);
    const auto values = getParameterValues();
    updateTransport(buffer.getNumSamples());
    engine.process(buffer, values, historyQueue);
}

void LoudnessControlAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    updateTransport(buffer.getNumSamples());
    engine.process(buffer, getParameterValues(), historyQueue, true);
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
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void LoudnessControlAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType().toString()))
            parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LoudnessControlAudioProcessor();
}
