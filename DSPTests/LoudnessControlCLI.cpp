#include "../Source/DSP/AudioEngine.h"
#include "AdaptiveReconstruction.h"
#include "PercussiveReconstruction.h"
#include "TrebleReconstruction.h"
#include "SourceTreble.h"
#include "ProfileTreble.h"
#include "AdaptiveExtensionMixer.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <optional>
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
enum class PitchTap { none, pilot, partials };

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
    dsp::DspVersion dspVersion = dsp::latestDspVersion;
    Tap tap = Tap::output;
    PitchTap pitchTap = PitchTap::none;
    juce::String pitchTrace;
    int pitchTrack = 1;
    double pitchGain = 1.0;
    double bweTarget = -1.0;
    std::array<float, params::dials.size()> dials {};
    std::array<float, params::toggles.size()> toggles {};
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
    if (flag == "--dry-mix") // Legacy command line syntax.
    {
        options.dials[static_cast<std::size_t>(params::DialId::wetMix)] = 100.0f - static_cast<float>(readNumber(flag, value, 0.0, 100.0));
        return true;
    }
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
        const auto& spec = params::toggles[i];
        options.toggles[i] = spec.isPercent && !value.equalsIgnoreCase("true") && !value.equalsIgnoreCase("false")
            ? static_cast<float>(0.01*readNumber(flag, value, 0.0, 100.0)) : (readBool(flag, value) ? 1.0f : 0.0f);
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
        else if (flag == "--dsp-version")
        {
            const auto found = std::find_if(dsp::dspVersions.begin(), dsp::dspVersions.end(),
                [&](auto version)
                {
                    const auto id = dsp::versionId(version);
                    return value == juce::String(id >> 8) + "-" + juce::String(id & 0xff);
                });
            if (found == dsp::dspVersions.end()) argumentError("Unknown DSP version: " + value.toStdString());
            options.dspVersion = *found;
        }
        else if (flag == deltaMonitoring) options.delta = readBool(flag, value);
        else if (flag == "--bwe-target-influence") options.bweTarget = 0.01*readNumber(flag, value, 0.0, 100.0);
        else if (flag == "--spectral-tap")
        {
            if (value == "pitch-pilot") options.pitchTap = PitchTap::pilot;
            else if (value == "pitch-partials") options.pitchTap = PitchTap::partials;
            else
            {
                const auto found = std::find_if(std::begin(tapNames), std::end(tapNames),
                                            [&](auto entry) { return value == entry.first; });
                if (found == std::end(tapNames)) argumentError("Unknown spectral tap: " + value.toStdString());
                options.tap = found->second;
            }
        }
        else if (flag == "--pitch-trace") options.pitchTrace = value;
        else if (flag == "--pitch-track") options.pitchTrack = readNumber(flag,value,1,dsp::HarmonicTracker::tracks);
        else if (flag == "--pitch-gain-db") options.pitchGain = dsp::fromDb(readNumber(flag,value,-30.0,30.0));
        else if (!setParameter(options, flag, value)) argumentError("Unknown option '" + flag + "'");
    }
    if (options.input.isEmpty() || options.output.isEmpty()) argumentError("--input and --output are required");
    if (options.delta && (options.tap != Tap::output || options.pitchTap != PitchTap::none))
        argumentError("Choose delta monitoring or an internal spectral tap");
    if (options.tap != Tap::output && options.pitchTap != PitchTap::none)
        argumentError("Choose one spectral tap");
    if (options.values().sidechain != options.sidechain.isNotEmpty())
        argumentError("--sidechain true and --sidechain-input must be supplied together");
    return options;
}

void printHelp()
{
    std::cout << std::boolalpha
              << "Usage: LoudnessControlCLI --input PATH --output PATH [options]\n"
              << "       LoudnessControlCLI bass --help   Standalone raw-source bass comparisons\n"
              << "       LoudnessControlCLI mixer --help  Adaptive extension and post-BWE SI\n"
              << "  --sidechain-input PATH    External key WAV for --sidechain true\n"
              << "  --dsp-version MAJOR-MINOR  DSP algorithm version (default latest)\n"
              << "  --bwe-target-influence %  Generator target weight, 0..100 (default follows spectral independence)\n"
              << "  --spectral-tap NAME      Write output (default), bass, treble, generated, pre-eq, post-eq,\n"
              << "                           match, air-send, eq-4k-db, eq-11k-db, or evidence-11k\n"
              << "                           pitch-pilot or pitch-partials (resynthesis)\n"
              << "  --pitch-track 1..2      Select the lowest or next-lowest track to audition\n"
              << "  --pitch-gain-db dB      Fixed gain for pitch audition (-30..30, default 0)\n"
              << "  --pitch-trace PATH      Write source-clock pitch/partial evidence as NDJSON\n"
              << "  --block-size N           Frames per call (1.." << maxBlockSize << ", default " << defaultBlockSize << ")\n"
              << "  " << deltaMonitoring << " BOOL   Output the production delta (default false)\n"
              << "  --help                   List arguments and parameter defaults\n"
              << "\nPlugin parameters (use one argument per value; BOOL is true/false or 1/0)\n";
    for (const auto& spec : params::dials)
        std::cout << "  " << flagFor(spec.id) << " " << spec.minimum << ".." << spec.maximum << " "
                  << spec.units << " (default " << spec.defaultValue << ")\n";
    for (const auto& spec : params::toggles)
        if (spec.isPercent)
            std::cout << "  " << flagFor(spec.id) << " 0..100 % (default " << (spec.defaultValue ? 100 : 0) << ")\n";
        else std::cout << "  " << flagFor(spec.id) << " BOOL (default " << spec.defaultValue << ")\n";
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

void renderBass(const juce::StringArray& args)
{
    if (args.size()==2 && args[1]=="--help")
    {
        std::cout << "LoudnessControlCLI bass --mode MODE --input WAV --output WAV\n"
                  << "  Modes: manual, adaptive, adaptive-revised, adaptive-closeout, difference, octave, dry,\n"
                  << "         percussion-nonlinear, percussion-resonator, treble-saturation, treble-detail,\n"
                  << "         treble-contour, treble-grain, treble-lift, treble-extend, combined\n"
                  << "  --mix true|false     Add unity dry to the generated signal (default false)\n"
                  << "  --gain-db -30..30    Fixed generated gain (default 0)\n"
                  << "  --donor-low Hz --donor-high Hz    Manual rectifier cutoffs (default 155, 920)\n"
                  << "  --receive-high Hz    Manual/adaptive rectifier low pass (default 220)\n"
                  << "  --suppression off|pre|post|both   Revised path only (default both)\n"
                  << "  --monitor tonal|percussive for adaptive-revised, donor for percussion\n"
                  << "  --with-harmonic true   Add the Phase 2C harmonic output at unity to percussion\n"
                  << "  Combined: --harmonic-db / --percussion-db / --treble-db  -30..30 or off (default 0)\n"
                  << "            --percussion-kind nonlinear|resonator, --treble-kind saturation|detail\n"
                  << "  --block-size N      Streaming render block size (default 512)\n"
                  << "  --evidence PATH     Optional adaptive-revised/percussion analysis CSV\n"
                  << "  --timing true|false  Print block processing ms per audio second, excluding WAV I/O\n";
        return;
    }
    using Mode=bass_test::Mode;
    using Revised=bass_test::AdaptiveReconstruction;
    using Percussion=bass_test::PercussiveReconstruction;
    using Treble=bass_test::TrebleReconstruction;
    juce::String input, output, name, evidencePath, suppressionName, monitorName;
    juce::String percussionKind="resonator",trebleKind="saturation";
    bool mix=false, donorSet=false, receiveSet=false, timing=false, withHarmonic=false, combinedOption=false;
    int blockSize=defaultBlockSize;
    double gain=1, low=155, high=920, receive=220;
    std::array<double,3> combinedGain {1,1,1};
    const std::array<std::string,3> gainFlags {"--harmonic-db","--percussion-db","--treble-db"};
    for (int i=1; i<args.size(); i+=2)
    {
        const auto flag=args[i].toStdString();
        if (i+1==args.size() || args[i+1].startsWith("--")) argumentError("Missing value for "+flag);
        const auto& v=args[i+1];
        if (flag=="--input") input=v;
        else if (flag=="--output") output=v;
        else if (flag=="--mode") name=v;
        else if (flag=="--mix") mix=readBool(flag,v);
        else if (flag=="--timing") timing=readBool(flag,v);
        else if (flag=="--with-harmonic") withHarmonic=readBool(flag,v);
        else if (flag=="--block-size") blockSize=readNumber(flag,v,1,maxBlockSize);
        else if (flag=="--percussion-kind") { percussionKind=v; combinedOption=true; }
        else if (flag=="--treble-kind") { trebleKind=v; combinedOption=true; }
        else if (const auto f=std::find(gainFlags.begin(),gainFlags.end(),flag); f!=gainFlags.end())
        {
            combinedGain[static_cast<std::size_t>(f-gainFlags.begin())]=
                v=="off" ? 0.0 : dsp::fromDb(readNumber(flag,v,-30.0,30.0));
            combinedOption=true;
        }
        else if (flag=="--suppression") suppressionName=v;
        else if (flag=="--monitor") monitorName=v;
        else if (flag=="--evidence") evidencePath=v;
        else if (flag=="--gain-db") gain=dsp::fromDb(readNumber(flag,v,-30.0,30.0));
        else if (flag=="--donor-low") { low=readNumber(flag,v,30.0,3000.0); donorSet=true; }
        else if (flag=="--donor-high") { high=readNumber(flag,v,50.0,5000.0); donorSet=true; }
        else if (flag=="--receive-high") { receive=readNumber(flag,v,40.0,600.0); receiveSet=true; }
        else argumentError("Unknown bass option "+flag);
    }
    const bool closeout=name=="adaptive-closeout";
    const bool revised=name=="adaptive-revised" || closeout;
    const bool combined=name=="combined";
    const bool harmonic=combined && combinedGain[0]>0;
    const bool percussion=name=="percussion-nonlinear" || name=="percussion-resonator" || (combined && combinedGain[1]>0);
    const bool treble=name=="treble-saturation" || name=="treble-detail" || (combined && combinedGain[2]>0);
    const bool profileTreble=name=="treble-lift" || name=="treble-extend";
    const bool sourceTreble=profileTreble || name=="treble-contour" || name=="treble-grain";
    const bool donorMonitor=percussion && monitorName=="donor";
    const std::pair<const char*,Mode> modes[]={{"dry",Mode::dry},{"manual",Mode::manual},{"adaptive",Mode::adaptive},
                                               {"difference",Mode::difference},{"octave",Mode::octave}};
    const auto found=std::find_if(std::begin(modes),std::end(modes),[&](auto m){return name==m.first;});
    if ((!revised && !percussion && !treble && !sourceTreble && !combined && found==std::end(modes)) || input.isEmpty() || output.isEmpty())
        argumentError("Expected --mode, --input and --output");
    const Mode mode=found==std::end(modes) ? Mode::adaptive : found->second;
    if (combinedOption && !combined) argumentError("Independent gains and candidate kinds require combined mode");
    if (percussionKind!="resonator" && percussionKind!="nonlinear") argumentError("Unknown percussion kind");
    if (trebleKind!="saturation" && trebleKind!="detail") argumentError("Unknown treble kind");
    if (combined && (gain!=1 || monitorName.isNotEmpty() || evidencePath.isNotEmpty() || withHarmonic || receiveSet))
        argumentError("Choose independent gains in combined mode");
    if (low>=high || (donorSet && mode!=Mode::manual)) argumentError("Choose ordered donor cutoffs in manual mode");
    if (receiveSet && (revised || percussion || treble || sourceTreble || (mode!=Mode::manual && mode!=Mode::adaptive)))
        argumentError("--receive-high requires manual or original adaptive mode");
    if (!revised && suppressionName.isNotEmpty()) argumentError("--suppression requires adaptive-revised");
    if (!revised && !percussion && (monitorName.isNotEmpty() || evidencePath.isNotEmpty()))
        argumentError("--monitor and --evidence require adaptive-revised or percussion mode");
    if (withHarmonic && (!percussion || donorMonitor)) argumentError("--with-harmonic requires percussion generation");
    auto suppression=Revised::Suppression::both;
    if (suppressionName=="off") suppression=Revised::Suppression::off;
    else if (suppressionName=="pre") suppression=Revised::Suppression::pre;
    else if (suppressionName=="post") suppression=Revised::Suppression::post;
    else if (suppressionName.isNotEmpty() && suppressionName!="both") argumentError("Unknown suppression mode");
    auto monitor=Revised::Monitor::generated;
    if (revised && monitorName=="tonal") monitor=Revised::Monitor::tonal;
    else if (revised && monitorName=="percussive") monitor=Revised::Monitor::percussive;
    else if (!donorMonitor && monitorName.isNotEmpty() && monitorName!="generated") argumentError("Unknown bass monitor");
    if (mix && (donorMonitor || monitor!=Revised::Monitor::generated)) argumentError("--mix requires the generated signal");
    if (timing && evidencePath.isNotEmpty()) argumentError("Use separate timing and evidence renders");
    if (mode==Mode::dry && (mix || gain!=1)) argumentError("Dry timing baseline requires unity gain and solo output");
    const auto cwd=juce::File::getCurrentWorkingDirectory();
    const auto source=cwd.getChildFile(input), dest=cwd.getChildFile(output);
    if (sameFile(source,dest) || dest.isDirectory()) argumentError("Choose a separate output WAV");
    std::optional<juce::TemporaryFile> evidenceTemp;
    std::ofstream evidence;
    if (evidencePath.isNotEmpty())
    {
        const auto path=cwd.getChildFile(evidencePath);
        if (sameFile(path,source) || sameFile(path,dest) || path.isDirectory()) argumentError("Choose a separate evidence file");
        const auto created=path.getParentDirectory().createDirectory();
        if (created.failed()) throw std::runtime_error(created.getErrorMessage().toStdString());
        evidenceTemp.emplace(path);
        evidence.open(std::filesystem::u8path(evidenceTemp->getFile().getFullPathName().toRawUTF8()));
        if (!evidence) throw std::runtime_error("Could not open bass evidence file");
        evidence.imbue(std::locale::classic());
        evidence << "sample,transient,percussive,tonal,noise,low_opportunity,low_attack";
        for (int i=0; i<bass_test::TonalActivity::bandCount; ++i)
            evidence << ",transient_" << i << ",percussive_" << i << ",tonal_" << i << ",noise_" << i << ",contamination_" << i;
        if (percussion)
            evidence << ",onset_sample,body_rise,shoulder_rise,frequency,spacing,confidence,body_fraction,gain,body_power,shoulder_power\n";
        else
        {
            for (int i=0; i<Revised::branchCount; ++i)
                evidence << ",quick_" << i << ",sustained_" << i << ",target_" << i << ",gain_" << i
                         << ",pre_low_" << i << ",pre_high_" << i;
            evidence << ",receive_sub,receive_bass,receive_body\n";
        }
    }
    juce::WavAudioFormat wav;
    auto reader=openWav(wav,source);
    if (donorSet && high>=0.44*reader->sampleRate) argumentError("Donor cutoff exceeds usable input bandwidth");
    const int channels=static_cast<int>(reader->numChannels);
    const auto dir=dest.getParentDirectory().createDirectory();
    if (dir.failed()) throw std::runtime_error(dir.getErrorMessage().toStdString());
    juce::TemporaryFile temp(dest);
    auto fileStream=temp.getFile().createOutputStream();
    auto* status=fileStream.get();
    std::unique_ptr<juce::OutputStream> stream=std::move(fileStream);
    auto writer=wav.createWriterFor(stream,juce::AudioFormatWriterOptions{}.withSampleRate(reader->sampleRate)
        .withNumChannels(channels).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!writer) throw std::runtime_error("Could not create float WAV");
    juce::ScopedNoDenormals noDenormals;
    std::optional<bass_test::Processor> processor;
    std::optional<Revised> reconstruction;
    std::optional<bass_test::TonalActivity> sharedAnalysis;
    std::optional<Percussion> percussionProcessor;
    std::optional<Treble> trebleProcessor;
    std::optional<bass_test::SourceTreble> sourceProcessor;
    std::optional<bass_test::ProfileTreble> profileProcessor;
    if (profileTreble)
        profileProcessor.emplace(reader->sampleRate,channels,name=="treble-extend");
    else if (sourceTreble)
    {
        using SourceMode=bass_test::SourceTreble::Mode;
        sourceProcessor.emplace(reader->sampleRate,channels,name=="treble-grain" ? SourceMode::grain : SourceMode::contour);
    }
    if (revised || withHarmonic || harmonic) reconstruction.emplace(reader->sampleRate,channels,suppression,monitor,closeout);
    if (percussion)
    {
        const bool resonator=combined ? percussionKind=="resonator" : name=="percussion-resonator";
        const auto candidate=resonator ? Percussion::Mode::resonator : Percussion::Mode::nonlinear;
        percussionProcessor.emplace(reader->sampleRate,channels,candidate,donorMonitor);
    }
    if (treble)
    {
        const bool detail=combined ? trebleKind=="detail" : name=="treble-detail";
        const auto candidate=detail ? Treble::Mode::detail : Treble::Mode::saturation;
        trebleProcessor.emplace(reader->sampleRate,channels,candidate);
    }
    if (!reconstruction && (percussion || treble)) sharedAnalysis.emplace().prepare(reader->sampleRate,channels);
    if (!percussion && !treble && !sourceTreble && !revised && !combined) processor.emplace(mode,reader->sampleRate,channels,low,high,receive);
    const int latency=profileProcessor ? profileProcessor->latency() : sourceProcessor ? sourceProcessor->latency()
        : treble ? Treble::latency : processor ? processor->latency() : 0;
    std::vector<dsp::Stereo> dry(latency+1);
    std::array<dsp::Stereo,Treble::latency> bassDelay {};
    int bassCursor=0;
    int cursor=0;
    juce::AudioBuffer<float> block(channels,blockSize);
    const auto length=reader->lengthInSamples;
    using Clock=std::chrono::steady_clock;
    Clock::duration elapsed {};
    for (juce::int64 pos=0; pos<length+latency;)
    {
        const int count=static_cast<int>(std::min<juce::int64>(blockSize,length+latency-pos));
        const int available=static_cast<int>(std::clamp<juce::int64>(length-pos,0,count));
        block.clear();
        if (available && !reader->read(&block,0,available,pos,true,true)) throw std::runtime_error("Bass input read failed");
        const auto start=timing ? Clock::now() : Clock::time_point{};
        for (int j=0; j<count; ++j)
        {
            dsp::Stereo x {block.getSample(0,j),channels==2 ? block.getSample(1,j) : 0.0f};
            dsp::Stereo y {};
            bool published=false;
            if (reconstruction) published=reconstruction->push(x,y);
            if (harmonic)
                for (int c=0; c<channels; ++c) y[c]=dsp::finiteFloat(combinedGain[0]*y[c]);
            if (sharedAnalysis) published=sharedAnalysis->push(x);
            if (percussionProcessor)
            {
                const auto& analysis=reconstruction ? reconstruction->analysis() : *sharedAnalysis;
                const auto wet=percussionProcessor->push(x,analysis,published);
                const double trim=combined ? combinedGain[1] : gain;
                for (int c=0; c<channels; ++c) y[c]=dsp::finiteFloat(y[c]+trim*wet[c]);
            }
            if (trebleProcessor)
            {
                const auto& analysis=reconstruction ? reconstruction->analysis() : *sharedAnalysis;
                const auto wet=trebleProcessor->push(x,published ? &analysis.frame() : nullptr);
                if (combined)
                {
                    std::swap(y,bassDelay[bassCursor]);
                    bassCursor=(bassCursor+1)%Treble::latency;
                    for (int c=0; c<channels; ++c) y[c]=dsp::finiteFloat(y[c]+combinedGain[2]*wet[c]);
                }
                else y=wet;
            }
            if (published && evidenceTemp)
            {
                const auto& f=reconstruction ? reconstruction->frame() : sharedAnalysis->frame();
                evidence << f.sample << ',' << f.transient << ',' << f.percussive << ',' << f.tonal << ','
                         << f.noise << ',' << f.lowOpportunity << ',' << f.lowAttack;
                for (const auto& b:f.bands)
                    evidence << ',' << b.transient << ',' << b.percussive << ',' << b.tonal << ',' << b.noise << ',' << b.contamination;
                if (percussionProcessor)
                {
                    const auto& e=percussionProcessor->evidence();
                    evidence << ',' << e.onset << ',' << e.bodyRise << ',' << e.shoulderRise << ',' << e.frequency
                             << ',' << e.harmonicSpacing << ',' << e.confidence << ',' << e.bodyFraction << ',' << e.gain
                             << ',' << e.bodyPower << ',' << e.shoulderPower;
                }
                else
                {
                    for (const auto& b:reconstruction->evidence())
                        evidence << ',' << b.quick << ',' << b.sustained << ',' << b.target << ',' << b.gain << ',' << b.preLow << ',' << b.preHigh;
                    for (double g:reconstruction->receiving()) evidence << ',' << g;
                }
                evidence << '\n';
            }
            if (processor) y=processor->push(x);
            if (sourceProcessor) y=sourceProcessor->push(x);
            if (profileProcessor) y=profileProcessor->push(x);
            if (mix)
            {
                dry[cursor]=x;
                if (++cursor>latency) cursor=0;
            }
            for (int c=0; c<channels; ++c)
                block.setSample(c,j,dsp::finiteFloat((percussion || combined ? 1.0 : gain)*y[c]+(mix ? dry[cursor][c] : 0.0)));
        }
        if (timing) elapsed+=Clock::now()-start;
        const int skip=static_cast<int>(std::clamp<juce::int64>(latency-pos,0,count));
        if (count>skip && !writer->writeFromAudioSampleBuffer(block,skip,count-skip)) throw std::runtime_error("Bass output write failed");
        pos+=count;
    }
    if (!writer->flush()) throw std::runtime_error("Bass WAV flush failed");
    status->flush();
    if (status->getStatus().failed()) throw std::runtime_error("Bass WAV write failed");
    writer.reset();
    if (!temp.overwriteTargetFileWithTemporary()) throw std::runtime_error("Could not publish bass WAV");
    if (evidenceTemp)
    {
        evidence.close();
        if (!evidence || !evidenceTemp->overwriteTargetFileWithTemporary())
            throw std::runtime_error("Could not publish bass evidence");
    }
    if (timing && length>0)
        std::cout << "processing_ms_per_audio_second "
                  << std::chrono::duration<double,std::milli>(elapsed).count()*reader->sampleRate/length << '\n';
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

struct PitchAudition
{
    using Tracker = dsp::HarmonicTracker;
    using Complex = std::complex<double>;
    static constexpr double tau = 6.28318530717958647692;
    struct Voice { std::array<Complex,2> amplitude {}; Complex step {1,0}; };
    struct Bank
    {
        std::array<Voice,Tracker::orders> voices {};
        int count = 0;
        dsp::Stereo next() noexcept
        {
            dsp::Stereo y {};
            for (int i = 0; i < count; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    auto& v = voices[i];
                    y[c] += dsp::finiteFloat(v.amplitude[c].real());
                    v.amplitude[c] *= v.step;
                }
            return y;
        }
    };
    TapBuffer& audio;
    const Options& options;
    double rate;
    int channels;
    std::int64_t length;
    std::ofstream trace;
    Bank before {}, current {};
    std::uint32_t pilotId = 0;
    int fade = 0, fadeLength = 1;

    void write(const Tracker::Frame& frame)
    {
        if (!trace.is_open() || frame.sample >= length) return;
        constexpr const char* states[] {"acquire","continue","release"};
        constexpr const char* verdicts[] {"supported","weak","nonprimitive","sparse_low_orders","owned"};
        trace << "{\"sample\":" << frame.sample << ",\"phase_sample\":" << frame.phaseSample << ",\"tracks\":[";
        for (int i = 0; i < frame.count; ++i)
        {
            const auto& t = frame.selected[i];
            if (i) trace << ',';
            trace << "{\"id\":" << t.id << ",\"state\":\"" << states[static_cast<int>(t.state)]
                  << "\",\"hz\":" << t.hz << ",\"confidence\":" << t.confidence << ",\"octave_risk\":" << t.octaveEvidence
                  << ",\"power\":" << t.power << ",\"partials\":[";
            for (int j = 0; j < t.count; ++j)
            {
                if (j) trace << ',';
                const auto& p = t.partials[j];
                trace << "{\"order\":" << p.order << ",\"hz\":" << p.hz << ",\"ownership\":" << p.ownership << ",\"channels\":[";
                for (int c = 0; c < channels; ++c)
                {
                    if (c) trace << ',';
                    trace << '[' << std::abs(p.amplitude[c]) << ',' << std::arg(p.amplitude[c]) << ']';
                }
                trace << "]}";
            }
            trace << "]}";
        }
        trace << "],\"hypotheses\":[";
        bool comma = false;
        for (const auto& h : frame.considered)
        {
            if (h.hz == 0.0) continue;
            if (comma) trace << ',';
            comma = true;
            trace << "{\"hz\":" << h.hz << ",\"score\":" << h.score << ",\"partials\":" << h.partials
                  << ",\"verdict\":\"" << verdicts[static_cast<int>(h.verdict)] << "\"}";
        }
        trace << "]}\n";
    }

    static void receiveFrame(void* context, const Tracker::Frame& frame) noexcept
    {
        auto& self = *static_cast<PitchAudition*>(context);
        self.write(frame);
        if (self.options.pitchTap == PitchTap::none) return;
        self.before = self.current;
        self.current = {};
        self.fadeLength = std::max(1,static_cast<int>(0.005*self.rate));
        self.fade = self.fadeLength;
        const int i = self.options.pitchTrack-1;
        if (i >= frame.count) { self.pilotId = 0; return; }
        const auto& t = frame.selected[i];
        if (self.options.pitchTap == PitchTap::pilot)
        {
            // Retain oscillator phase from the preceding frame when the ID survives.
            double phase = 0.0;
            if (self.pilotId == t.id && self.before.count && std::abs(self.before.voices[0].amplitude[0]) > 0.0)
                phase = std::arg(self.before.voices[0].amplitude[0]);
            self.pilotId = t.id;
            const auto z = std::polar(t.confidence*std::sqrt(2.0*t.power/self.channels),phase);
            self.current.voices[0] = {{z,z}, std::polar(1.0,tau*t.hz/self.rate)};
            self.current.count = 1;
            return;
        }
        for (int j = 0; j < t.count; ++j)
        {
            const auto& p = t.partials[j];
            const auto advance = std::polar(p.ownership, tau*p.hz*(frame.sample-frame.phaseSample)/self.rate);
            auto& voice = self.current.voices[j];
            for (int c = 0; c < self.channels; ++c) voice.amplitude[c] = p.amplitude[c]*advance;
            voice.step = std::polar(1.0,tau*p.hz/self.rate);
        }
        self.current.count = t.count;
    }

    static void sample(void* context) noexcept
    {
        auto& self = *static_cast<PitchAudition*>(context);
        auto y = self.current.next();
        if (self.fade > 0)
        {
            const auto old = self.before.next();
            const double mix = static_cast<double>(self.fade--)/self.fadeLength;
            for (int c = 0; c < self.channels; ++c) y[c] = dsp::finiteFloat(old[c]*mix+y[c]*(1.0-mix));
        }
        for (int c = 0; c < self.channels; ++c) y[c] = dsp::finiteFloat(y[c]*self.options.pitchGain);
        TapBuffer::receive(&self.audio,y);
    }
};

using ExtensionMixer=bass_test::AdaptiveExtensionMixer;

void render(const Options& options,const ExtensionMixer::Settings* mixerSettings=nullptr)
{
    const auto working = juce::File::getCurrentWorkingDirectory();
    const auto input = working.getChildFile(options.input), output = working.getChildFile(options.output);
    const auto values = options.values();
    const auto key = values.sidechain ? working.getChildFile(options.sidechain) : juce::File {};
    if (sameFile(input, output) || (values.sidechain && sameFile(key, output)))
        argumentError("--output must be different from the input and external key");
    if (output.isDirectory()) argumentError("--output must name a file");
    const auto tracePath = options.pitchTrace.isNotEmpty() ? working.getChildFile(options.pitchTrace) : juce::File {};
    if (options.pitchTrace.isNotEmpty() &&
        (tracePath.isDirectory() || sameFile(tracePath,input) || sameFile(tracePath,output) ||
         (values.sidechain && sameFile(tracePath,key))))
        argumentError("--pitch-trace must name a separate file");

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
    dsp::HistoryQueue history { false }; // The offline renderer has no history display.
    std::unique_ptr<ExtensionMixer> mixer;
    if (mixerSettings) mixer=std::make_unique<ExtensionMixer>(rate,channels,*mixerSettings);
    const bool useEngine=!mixer || (mixerSettings->tap==ExtensionMixer::Tap::final && values.spectralIndependence>0);
    if (useEngine)
    {
        engine.prepare(rate, options.blockSize, channels);
        engine.playbackStarted();
    }
    const auto latency = useEngine ? engine.getLatencySamples() : 0;
    TapBuffer captured;
    const bool pitchTapping = options.pitchTap != PitchTap::none;
    const bool tapping = options.tap != Tap::output || pitchTapping;
    if (tapping) captured.audio.setSize(channels, options.blockSize+latency);
    PitchAudition audition {captured,options,rate,channels,frames};
    std::unique_ptr<juce::TemporaryFile> traceTemp;
    if (options.pitchTrace.isNotEmpty())
    {
        const auto created = tracePath.getParentDirectory().createDirectory();
        if (created.failed()) throw std::runtime_error(created.getErrorMessage().toStdString());
        traceTemp = std::make_unique<juce::TemporaryFile>(tracePath);
        audition.trace.open(std::filesystem::u8path(traceTemp->getFile().getFullPathName().toRawUTF8()));
        if (!audition.trace) throw std::runtime_error("Could not open pitch trace");
        audition.trace.imbue(std::locale::classic());
        audition.trace << std::setprecision(10);
    }
    if (pitchTapping || traceTemp)
    {
        // A regular spectral tap can still accompany a trace on the same run.
        dsp::SpectralBalance::Diagnostics d {options.bweTarget, options.tap, &audition, nullptr,
                                            PitchAudition::receiveFrame, pitchTapping ? PitchAudition::sample : nullptr};
        if (options.tap != Tap::output)
            d.emit = [](void* ctx, dsp::Stereo y) noexcept { TapBuffer::receive(&static_cast<PitchAudition*>(ctx)->audio,y); };
        engine.setSpectralDiagnostics(d);
    }
    else engine.setSpectralDiagnostics({options.bweTarget, options.tap, &captured, tapping ? TapBuffer::receive : nullptr});
    using Frame = decltype(reader->lengthInSamples);
    Frame toSkip = latency, written = 0;
    juce::AudioBuffer<float> audio(channels, options.blockSize), keyAudio(keyChannels, options.blockSize);
    const int advance=mixer ? mixer->latency() : 0;
    if (advance)
    {
        juce::AudioBuffer<float> prime(channels,advance);
        prime.clear();
        const int n=static_cast<int>(std::min<Frame>(frames,advance));
        if (n && !reader->read(&prime,0,n,0,true,true)) throw std::runtime_error("Mixer prefill failed");
        for (int i=0;i<advance;++i)
            mixer->push({prime.getSample(0,i),channels==2 ? prime.getSample(1,i) : 0.f});
    }
    // Each DSP input frame consumes one output-clock tick. Feed latency frames
    // of silence, then discard the same number of initial output frames.
    for (Frame offset = 0, total = frames + latency; offset < total;)
    {
        const int count = static_cast<int>(std::min<Frame>(options.blockSize, total-offset));
        const int available = static_cast<int>(std::clamp<Frame>(frames-offset-advance, 0, count));
        if (available < count)
        {
            audio.clear(available, count-available);
            if (sidechain) keyAudio.clear(available, count-available);
        }
        if (available > 0 &&
            (!reader->read(&audio, 0, available, offset+advance, true, true) ||
             (sidechain && !sidechain->read(&keyAudio, 0, available, offset, true, true))))
            throw std::runtime_error("Failed to read WAV data at frame " + std::to_string(offset));
        if (mixer)
            for (int i=0;i<count && offset+i<frames;++i)
            {
                const auto out=mixer->push({audio.getSample(0,i),channels==2 ? audio.getSample(1,i) : 0.f});
                for (int c=0;c<channels;++c) audio.setSample(c,i,out[c]);
            }
        if (useEngine) engine.process(audio.getArrayOfWritePointers(), channels, count, values, history, false,
                       sidechain ? keyAudio.getArrayOfReadPointers() : nullptr, keyChannels, options.dspVersion);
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
    if (traceTemp)
    {
        audition.trace.close();
        if (!audition.trace || !traceTemp->overwriteTargetFileWithTemporary())
            throw std::runtime_error("Could not save pitch trace");
    }
}

void renderMixer(const juce::StringArray& args)
{
    if (args.size()==2 && args[1]=="--help")
    {
        std::cout<<"mixer --input WAV --output WAV --si 0..100 --speed 0..100\n"
                 <<"  --tap final|pre-si|generated|harmonic|percussion|lift (default final)\n"
                 <<"  --harmonic-db / --percussion-db / --lift-db auto|off|-60..48 (absolute wet gain)\n"
                 <<"  --bwe true|false (default true), --block-size 1..65536\n";
        return;
    }
    Options options;
    ExtensionMixer::Settings s;
    using M=ExtensionMixer::Tap;
    const std::pair<const char*,M> taps[]={{"final",M::final},{"pre-si",M::preSI},{"generated",M::generated},
        {"harmonic",M::harmonic},{"percussion",M::percussion},{"lift",M::lift}};
    const std::array<std::string,3> flags {"--harmonic-db","--percussion-db","--lift-db"};
    for (int i=1;i<args.size();i+=2)
    {
        const auto flag=args[i].toStdString();
        if (i+1==args.size() || args[i+1].startsWith("--")) argumentError("Missing value for "+flag);
        const auto& v=args[i+1];
        if (flag=="--input") options.input=v;
        else if (flag=="--output") options.output=v;
        else if (flag=="--si") s.si=.01*readNumber(flag,v,0.,100.);
        else if (flag=="--speed") s.speed=.01*readNumber(flag,v,0.,100.);
        else if (flag=="--bwe") s.enabled=readBool(flag,v);
        else if (flag=="--block-size") options.blockSize=readNumber(flag,v,1,maxBlockSize);
        else if (flag=="--tap")
        {
            const auto t=std::find_if(std::begin(taps),std::end(taps),[&](auto item){return v==item.first;});
            if (t==std::end(taps)) argumentError("Unknown mixer tap");
            s.tap=t->second;
        }
        else if (const auto f=std::find(flags.begin(),flags.end(),flag);f!=flags.end())
            s.fixed[f-flags.begin()]=v=="auto" ? -1 : v=="off" ? 0 : dsp::fromDb(readNumber(flag,v,-60.,48.));
        else argumentError("Unknown mixer option "+flag);
    }
    if (options.input.isEmpty() || options.output.isEmpty()) argumentError("Expected --input and --output");
    options.dials[static_cast<size_t>(params::DialId::speed)]=static_cast<float>(100*s.speed);
    options.dials[static_cast<size_t>(params::DialId::spectralIndependence)]=static_cast<float>(100*s.si);
    options.dials[static_cast<size_t>(params::DialId::upward)]=0;
    options.dials[static_cast<size_t>(params::DialId::downward)]=0;
    for (auto toggle:{params::ToggleId::bandwidthExtension,params::ToggleId::silenceEnabled,params::ToggleId::limiterEnabled})
        options.toggles[static_cast<size_t>(toggle)]=false;
    render(options,&s);
}

int run(const juce::StringArray& arguments)
{
    if (arguments.size() == 1 && (arguments[0] == "--help" || arguments[0] == "-h"))
    {
        printHelp();
        return 0;
    }
    try
    {
        if (arguments[0]=="bass") renderBass(arguments);
        else if (arguments[0]=="mixer") renderMixer(arguments);
        else render(parse(arguments));
    }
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
