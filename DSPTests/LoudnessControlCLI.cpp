#include "../Source/DSP/AudioEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
namespace params = loudness::parameters;
namespace dsp = loudness::dsp;
constexpr int defaultBlockSize = 512;
constexpr int maxBlockSize = 65536;
constexpr auto deltaMonitoring = "--delta-monitoring";
using Tap = dsp::SpectralBalance::Tap;
constexpr std::pair<const char*, Tap> tapNames[] {
    {"output", Tap::output}, {"bass", Tap::bass}, {"treble", Tap::treble}, {"generated", Tap::generated},
    {"pre-eq", Tap::preEq}, {"post-eq", Tap::postEq}, {"match", Tap::match},
    {"air-send", Tap::airSend}, {"eq-4k-db", Tap::eq4k}, {"eq-11k-db", Tap::eq11k}, {"evidence-11k", Tap::evidence11k}
};

struct Options
{
    Options()
    {
        for (std::size_t i = 0; i < dials.size(); ++i) dials[i] = params::dials[i].defaultValue;
        for (std::size_t i = 0; i < toggles.size(); ++i) toggles[i] = params::toggles[i].defaultValue;
        for (std::size_t i = 0; i < speeds.size(); ++i) speeds[i] = params::defaultSpeedLane(params::speedControls[i]);
    }

    params::Values values() const noexcept
    {
        return params::resolveValues(
            [this](params::DialId id) { return dials[static_cast<std::size_t>(id)]; },
            [this](params::ToggleId id) { return toggles[static_cast<std::size_t>(id)]; },
            [this](params::SpeedId id) { return speeds[static_cast<std::size_t>(id)]; }, delta);
    }

    juce::String input, output, sidechain;
    int blockSize = defaultBlockSize;
    bool delta = false;
    Tap tap = Tap::output;
    double bweTarget = -1.0;
    std::array<float, params::dials.size()> dials {};
    std::array<bool, params::toggles.size()> toggles {};
    std::array<float, params::speedControls.size()> speeds {};
};

std::string flagFor(const char* id)
{
    std::string flag = "--";
    for (; *id != '\0'; ++id)
    {
        if (*id >= 'A' && *id <= 'Z')
        {
            flag += '-';
            flag += static_cast<char>(*id - 'A' + 'a');
        }
        else flag += *id;
    }
    return flag;
}

[[noreturn]] void argumentError(const std::string& message) { throw std::invalid_argument(message); }

template <typename Number>
Number readNumber(const std::string& flag, const juce::String& value, Number low, Number high)
{
    std::istringstream stream(value.toStdString());
    stream.imbue(std::locale::classic());
    Number number {};
    if (!(stream >> std::noskipws >> number) || !stream.eof() ||
        !std::isfinite(number) || number < low || number > high)
        argumentError(flag + " expects a value in [" + std::to_string(low) + ", " + std::to_string(high)
                      + "], got '" + value.toStdString() + "'");
    return number;
}

bool readBool(const std::string& flag, const juce::String& value)
{
    if (value.equalsIgnoreCase("true") || value == "1") return true;
    if (value.equalsIgnoreCase("false") || value == "0") return false;
    argumentError(flag + " expects true or false, got '" + value.toStdString() + "'");
}

bool setParameter(Options& options, const std::string& flag, const juce::String& value)
{
    for (std::size_t i = 0; i < params::dials.size(); ++i)
    {
        const auto& spec = params::dials[i];
        if (flag != flagFor(spec.id)) continue;
        options.dials[i] = static_cast<float>(readNumber(flag, value, double{spec.minimum}, double{spec.maximum}));
        return true;
    }
    for (std::size_t i = 0; i < params::toggles.size(); ++i)
    {
        if (flag != flagFor(params::toggles[i].id)) continue;
        options.toggles[i] = readBool(flag, value);
        return true;
    }
    for (std::size_t i = 0; i < params::speedControls.size(); ++i)
    {
        const auto& spec = params::speedControls[i];
        if (flag != flagFor(spec.id)) continue;
        if (!spec.isPercent) options.speeds[i] = readBool(flag, value) ? 1.0f : 0.0f;
        else if (value.equalsIgnoreCase("shared")) options.speeds[i] = params::sharedSpeedLane;
        else options.speeds[i] = static_cast<float>(readNumber(flag, value, double{params::sharedSpeedLane},
                                                              double{params::maxDirectionalSpeed}));
        return true;
    }
    return false;
}

Options parse(const juce::StringArray& arguments)
{
    Options options;
    for (int i = 0; i < arguments.size(); i += 2)
    {
        const auto flag = arguments[i].toStdString();
        if (flag.compare(0, 2, "--") != 0) argumentError("Expected an option, got '" + flag + "'");
        if (i+1 == arguments.size() || arguments[i+1].startsWith("--"))
            argumentError("Missing value for " + flag);
        const auto& value = arguments[i+1];
        if (flag == "--input") options.input = value;
        else if (flag == "--output") options.output = value;
        else if (flag == "--sidechain-input") options.sidechain = value;
        else if (flag == "--block-size") options.blockSize = readNumber(flag, value, 1, maxBlockSize);
        else if (flag == deltaMonitoring) options.delta = readBool(flag, value);
        else if (flag == "--bwe-target-influence") options.bweTarget = 0.01*readNumber(flag, value, 0.0, 100.0);
        else if (flag == "--spectral-tap")
        {
            const auto found = std::find_if(std::begin(tapNames), std::end(tapNames),
                                            [&](auto entry) { return value == entry.first; });
            if (found == std::end(tapNames)) argumentError("Unknown spectral tap: " + value.toStdString());
            options.tap = found->second;
        }
        else if (!setParameter(options, flag, value)) argumentError("Unknown option '" + flag + "'");
    }
    if (options.input.isEmpty() || options.output.isEmpty()) argumentError("--input and --output are required");
    if (options.delta && options.tap != Tap::output) argumentError("Choose delta monitoring or an internal spectral tap");
    if (options.values().sidechain != options.sidechain.isNotEmpty())
        argumentError("--sidechain true and --sidechain-input must be supplied together");
    return options;
}

void printHelp()
{
    std::cout << std::boolalpha
              << "Usage: LoudnessControlCLI --input PATH --output PATH [options]\n"
              << "  --sidechain-input PATH    External key WAV for --sidechain true\n"
              << "  --bwe-target-influence %  Generator target weight, 0..100 (default follows spectral independence)\n"
              << "  --spectral-tap NAME      Write output (default), bass, treble, generated, pre-eq, post-eq,\n"
              << "                           match, air-send, eq-4k-db, eq-11k-db, or evidence-11k\n"
              << "  --block-size N           Frames per call (1.." << maxBlockSize << ", default " << defaultBlockSize << ")\n"
              << "  " << deltaMonitoring << " BOOL   Output the production delta (default false)\n"
              << "  --help                   List arguments and parameter defaults\n"
              << "\nPlugin parameters (use one argument per value; BOOL is true/false or 1/0)\n";
    for (const auto& spec : params::dials)
        std::cout << "  " << flagFor(spec.id) << " " << spec.minimum << ".." << spec.maximum << " "
                  << spec.units << " (default " << spec.defaultValue << ")\n";
    for (const auto& spec : params::toggles)
        std::cout << "  " << flagFor(spec.id) << " BOOL (default " << spec.defaultValue << ")\n";
    for (const auto& spec : params::speedControls)
    {
        std::cout << "  " << flagFor(spec.id);
        if (spec.isPercent)
            std::cout << " 0.." << params::maxDirectionalSpeed << " % or shared ("
                      << params::sharedSpeedLane << ", default shared)\n";
        else
            std::cout << " BOOL (default " << (params::defaultSpeedLane(spec) != 0.0f) << ")\n";
    }
}

std::unique_ptr<juce::AudioFormatReader> openWav(juce::WavAudioFormat& format, const juce::File& file)
{
    auto stream = file.createInputStream();
    if (stream == nullptr) throw std::runtime_error("Could not open " + file.getFullPathName().toStdString());
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(stream.release(), true));
    if (reader == nullptr || (reader->numChannels != 1 && reader->numChannels != 2) ||
        !std::isfinite(reader->sampleRate) || reader->sampleRate < 4000.0 ||
        (reader->usesFloatingPointData ? reader->bitsPerSample != 32
                                      : reader->bitsPerSample != 16 && reader->bitsPerSample != 24 && reader->bitsPerSample != 32))
        throw std::runtime_error("Expected mono or stereo 16/24/32-bit PCM or 32-bit float WAV at 4 kHz or higher: "
                                 + file.getFullPathName().toStdString());
    return reader;
}

bool sameFile(const juce::File& first, const juce::File& second)
{
    if (first == second) return true;
    std::error_code error;
    return std::filesystem::equivalent(std::filesystem::u8path(first.getFullPathName().toRawUTF8()),
                                       std::filesystem::u8path(second.getFullPathName().toRawUTF8()), error);
}

// The DSP emits on the source clock when a buffered acquisition hop completes.
// Drain once per offline block. The extra latency allowance exceeds a pending hop.
struct TapBuffer
{
    juce::AudioBuffer<float> audio;
    int used = 0;
    bool overflow = false;
    static void receive(void* context, dsp::Stereo frame) noexcept
    {
        auto& self = *static_cast<TapBuffer*>(context);
        if (self.used == self.audio.getNumSamples()) { self.overflow = true; return; }
        for (int c = 0; c < self.audio.getNumChannels(); ++c) self.audio.setSample(c, self.used, frame[c]);
        ++self.used;
    }
};

void render(const Options& options)
{
    const auto working = juce::File::getCurrentWorkingDirectory();
    const auto input = working.getChildFile(options.input), output = working.getChildFile(options.output);
    const auto values = options.values();
    const auto key = values.sidechain ? working.getChildFile(options.sidechain) : juce::File {};
    if (sameFile(input, output) || (values.sidechain && sameFile(key, output)))
        argumentError("--output must be different from the input and external key");
    if (output.isDirectory()) argumentError("--output must name a file");

    juce::WavAudioFormat wav;
    auto reader = openWav(wav, input);
    auto sidechain = values.sidechain ? openWav(wav, key) : nullptr;
    const auto frames = reader->lengthInSamples;
    const auto rate = reader->sampleRate;
    if (sidechain && (sidechain->sampleRate != rate || sidechain->lengthInSamples != frames))
        throw std::runtime_error("External key WAV must match the input sample rate and frame count");

    const auto result = output.getParentDirectory().createDirectory();
    if (result.failed()) throw std::runtime_error(result.getErrorMessage().toStdString());
    juce::TemporaryFile temporary(output);
    auto fileStream = temporary.getFile().createOutputStream();
    auto* outputStream = fileStream.get();
    std::unique_ptr<juce::OutputStream> stream = std::move(fileStream);
    const int channels = static_cast<int>(reader->numChannels);
    const int keyChannels = sidechain ? static_cast<int>(sidechain->numChannels) : 0;
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(channels).withBitsPerSample(32)
        .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (writer == nullptr) throw std::runtime_error("Could not create the output WAV");

    juce::ScopedNoDenormals noDenormals;
    dsp::AudioEngine engine;
    dsp::HistoryQueue history;
    engine.prepare(rate, options.blockSize, channels);
    engine.playbackStarted();
    history.setPlayback(dsp::Playback::stopped); // Suppresses visualization only.
    const auto latency = engine.getLatencySamples();
    TapBuffer captured;
    const bool tapping = options.tap != Tap::output;
    if (tapping) captured.audio.setSize(channels, options.blockSize+latency);
    engine.setSpectralDiagnostics({options.bweTarget, options.tap, &captured, tapping ? TapBuffer::receive : nullptr});
    using Frame = decltype(reader->lengthInSamples);
    Frame toSkip = latency, written = 0;
    juce::AudioBuffer<float> audio(channels, options.blockSize), keyAudio(keyChannels, options.blockSize);
    // Each DSP input frame consumes one output-clock tick. Feed latency frames
    // of silence, then discard the same number of initial output frames.
    for (Frame offset = 0, total = frames + latency; offset < total;)
    {
        const int count = static_cast<int>(std::min<Frame>(options.blockSize, total-offset));
        const int available = static_cast<int>(std::clamp<Frame>(frames-offset, 0, count));
        if (available < count)
        {
            audio.clear(available, count-available);
            if (sidechain) keyAudio.clear(available, count-available);
        }
        if (available > 0 &&
            (!reader->read(&audio, 0, available, offset, true, true) ||
             (sidechain && !sidechain->read(&keyAudio, 0, available, offset, true, true))))
            throw std::runtime_error("Failed to read WAV data at frame " + std::to_string(offset));
        engine.process(audio.getArrayOfWritePointers(), channels, count, values, history, false,
                       sidechain ? keyAudio.getArrayOfReadPointers() : nullptr, keyChannels);
        const int skip = static_cast<int>(std::min<Frame>(toSkip, count));
        toSkip -= skip;
        if (captured.overflow) throw std::runtime_error("Spectral tap exceeded its block capacity");
        const int emit = tapping ? static_cast<int>(std::min<Frame>(captured.used, frames-written)) : count-skip;
        if (emit && !writer->writeFromAudioSampleBuffer(tapping ? captured.audio : audio, tapping ? 0 : skip, emit))
            throw std::runtime_error("Failed to write output WAV data");
        written += emit;
        captured.used = 0;
        offset += count;
    }
    if (written != frames || !writer->flush()) throw std::runtime_error("Failed to finalise the output WAV");
    outputStream->flush();
    if (outputStream->getStatus().failed())
        throw std::runtime_error(outputStream->getStatus().getErrorMessage().toStdString());
    writer.reset();
    if (!temporary.overwriteTargetFileWithTemporary())
        throw std::runtime_error("Could not save " + output.getFullPathName().toStdString());
}

int run(const juce::StringArray& arguments)
{
    if (arguments.size() == 1 && (arguments[0] == "--help" || arguments[0] == "-h"))
    {
        printHelp();
        return 0;
    }
    try { render(parse(arguments)); }
    catch (const std::invalid_argument& error)
    {
        std::cerr << "LoudnessControlCLI: " << error.what() << "\nUse --help for options.\n";
        return 2;
    }
    catch (const std::exception& error)
    {
        std::cerr << "LoudnessControlCLI: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
}

#if JUCE_WINDOWS
int wmain(int argc, wchar_t* argv[])
#else
int main(int argc, char* argv[])
#endif
{
    juce::StringArray arguments;
    for (int i = 1; i < argc; ++i) arguments.add(juce::String(argv[i]));
    return run(arguments);
}
