#include "ReleaseUpdates.h"

#if JUCE_WINDOWS || JUCE_MAC
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace loudness::ui
{
namespace
{
#ifdef LOUDNESS_UPDATE_TEST_REPOSITORY
constexpr auto endpoint = "https://api.github.com/repos/" LOUDNESS_UPDATE_TEST_REPOSITORY "/releases/latest";
constexpr auto releasePage = "https://github.com/" LOUDNESS_UPDATE_TEST_REPOSITORY "/releases/tag/";
#else
constexpr auto endpoint = "https://api.github.com/repos/JaimeShirazi/LoudnessControl/releases/latest";
constexpr auto releasePage = "https://github.com/JaimeShirazi/LoudnessControl/releases/tag/";
#endif
#if JUCE_WINDOWS
constexpr auto formatPrefix = "Formats-Windows:";
constexpr std::array assetSuffixes { "-Windows-x64.exe" };
#else
constexpr auto formatPrefix = "Formats-macOS:";
constexpr std::array assetSuffixes { "-macOS-universal.dmg", "-macOS-universal.pkg" };
#endif
constexpr int responseLimit = 256 * 1024;
constexpr juce::int64 minute = 60 * 1000, day = 24 * 60 * minute;
using Clock = std::chrono::steady_clock;
using Version = std::array<int, 3>;

std::optional<Version> parseTag(const juce::String& tag)
{
    if (!tag.startsWithChar('v') || tag.length() < 6 || tag.length() > 12) return {};
    const auto fields = juce::StringArray::fromTokens(tag.substring(1), ".", "");
    if (fields.size() != 3) return {};
    Version result {};
    for (int i = 0; i < fields.size(); ++i)
    {
        const auto& field = fields[i];
        if (field.isEmpty() || field.length() > 3 || !field.containsOnly("0123456789")
            || (field.length() > 1 && field.startsWithChar('0'))) return {};
        result[static_cast<size_t>(i)] = field.getIntValue();
        if (result[static_cast<size_t>(i)] > 255) return {};
    }
    return result;
}

juce::String plainNote(const juce::String& source)
{
    juce::String note;
    for (auto ch : source.substring(0, 92))
        if (ch >= 32 && !(ch >= 127 && ch <= 159) && !(ch >= 0x200b && ch <= 0x200f)
            && !(ch >= 0x2028 && ch <= 0x202e) && !(ch >= 0x2060 && ch <= 0x206f))
            note += juce::String::charToString(ch);
    if (source.length() > 92) note += "...";
    return note.trim();
}

juce::StringArray parseFormats(const juce::String& list)
{
    auto formats = juce::StringArray::fromTokens(list, ",", "");
    formats.trim();
    formats.removeEmptyStrings();
    for (const auto& format : formats)
        if (format != "VST3" && format != "AU" && format != "AUv3" && format != "AAX" && format != "Standalone")
            return {};
    return formats;
}

struct Candidate
{
    ReleaseUpdates::Update update;
    juce::StringArray formats;
};

std::optional<Candidate> readRelease(const juce::var& release)
{
    const auto draft = release.getProperty("draft", {});
    const auto prerelease = release.getProperty("prerelease", {});
    const auto tag = release.getProperty("tag_name", {});
    if (!draft.isBool() || !prerelease.isBool() || !tag.isString() || !release.getProperty("assets", {}).isArray()) return {};
    Candidate candidate;
    candidate.update.tag = tag.toString();
    if (bool(draft) || bool(prerelease) || !parseTag(candidate.update.tag)) return Candidate {};

    const auto assetBase = "LoudnessControl-" + candidate.update.tag.substring(1);
    const auto assets = release.getProperty("assets", {});
    bool uploaded = false;
    for (const auto& asset : *assets.getArray())
    {
        const auto name = asset.getProperty("name", {}).toString();
        if (asset.getProperty("state", {}).toString() == "uploaded"
            && std::any_of(assetSuffixes.begin(), assetSuffixes.end(), [&](const char* suffix) { return name == assetBase + suffix; }))
        {
            uploaded = true;
            break;
        }
    }
    if (!uploaded) return Candidate {};

    const auto lines = juce::StringArray::fromLines(release.getProperty("body", {}).toString().substring(0, 8192));
    bool hasFormatLine = false;
    for (const auto& line : lines)
    {
        const auto trimmed = line.trim();
        if (trimmed.startsWith(formatPrefix))
        {
            if (hasFormatLine) return Candidate {};
            hasFormatLine = true;
            candidate.formats = parseFormats(trimmed.fromFirstOccurrenceOf(":", false, false));
        }
        else if (!hasFormatLine && candidate.update.notes.size() < 3
                 && (trimmed.startsWith("- ") || trimmed.startsWith("* ")))
        {
            auto note = plainNote(trimmed.substring(2).trim());
            if (note.isNotEmpty()) candidate.update.notes.add(std::move(note));
        }
    }
    if (candidate.formats.isEmpty()) return Candidate {};
    return candidate;
}

juce::File settingsDirectory()
{
    auto directory = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    directory = directory.getChildFile("Application Support");
   #endif
    directory = directory.getChildFile("LoudnessControl");
   #ifdef LOUDNESS_UPDATE_TEST_REPOSITORY
    directory = directory.getChildFile("UpdateTests/" LOUDNESS_UPDATE_TEST_REPOSITORY);
   #endif
    return directory;
}

struct Outcome
{
    std::optional<Candidate> candidate;
    juce::int64 retry = minute;
    bool rateLimited = false;
};

class ConnectionStop final : public juce::WebInputStream::Listener
{
public:
    ConnectionStop(const std::atomic<bool>& stopping, Clock::time_point by) : stop(stopping), deadline(by) {}
    bool postDataSendProgress(juce::WebInputStream&, int, int) override { return !expired(); }
    bool expired() const { return stop.load() || Clock::now() >= deadline; }
private:
    const std::atomic<bool>& stop;
    const Clock::time_point deadline;
};
}

struct ReleaseUpdates::Impl
{
    const juce::File directory = settingsDirectory();
    const juce::File consentFile = directory.getChildFile("update-consent.txt");
    const juce::File cacheFile = directory.getChildFile("update-cache.json");
    Consent preference = Consent::undecided;
    State state = State::idle;
    bool prompted = false;
    Candidate last;
    juce::int64 attempted = 0, retryAfter = 0;

    std::mutex requestMutex;
    std::atomic<bool> cancelled { false };
    std::shared_ptr<juce::WebInputStream> reading;
    std::optional<Outcome> finished;
    Clock::time_point deadline;
    std::thread worker;

    ~Impl()
    {
        if (worker.joinable())
        {
            cancel();
            worker.join();
        }
    }

    void readSettings()
    {
        const auto choice = consentFile.getSize() <= 8 ? consentFile.loadFileAsString().trim() : juce::String();
        if (choice == "on") preference = Consent::on;
        if (choice == "off") preference = Consent::off;

        if (worker.joinable() || cacheFile.getSize() > 4096) return;
        const auto data = juce::JSON::parse(cacheFile.loadFileAsString());
        const auto savedAt = static_cast<juce::int64>(data.getProperty("attempted", {}));
        const auto now = juce::Time::currentTimeMillis();
        if (savedAt < attempted || savedAt > now || savedAt <= 0) return;
        attempted = savedAt;
        retryAfter = juce::jlimit(juce::int64{0}, now + day, static_cast<juce::int64>(data.getProperty("retryAfter", {})));
        last = {};
        const auto tag = data.getProperty("tag", {}).toString();
        if (!parseTag(tag)) return;
        last.formats = parseFormats(data.getProperty("formats", {}).toString());
        last.update.tag = tag;
        const auto notes = data.getProperty("notes", {});
        if (const auto* array = notes.getArray())
            for (int i = 0; i < juce::jmin(3, array->size()); ++i)
                if ((*array)[i].isString()) last.update.notes.add(plainNote((*array)[i].toString()));
    }

    void save()
    {
        auto data = juce::DynamicObject::Ptr(new juce::DynamicObject());
        data->setProperty("attempted", attempted);
        data->setProperty("retryAfter", retryAfter);
        data->setProperty("tag", last.update.tag);
        data->setProperty("formats", last.formats.joinIntoString(","));
        juce::Array<juce::var> notes;
        for (const auto& note : last.update.notes) notes.add(note);
        data->setProperty("notes", notes);
        if (directory.createDirectory().wasOk())
            cacheFile.replaceWithText(juce::JSON::toString(juce::var(data.get()), true));
    }

    void start(bool manual)
    {
        if (worker.joinable()) return;
        const auto now = juce::Time::currentTimeMillis();
        if (!manual && (preference != Consent::on || now - attempted < day)) return;
        if (now < retryAfter)
        {
            if (manual) state = State::retryLater;
            return;
        }
        attempted = now;
        save();
        state = State::checking;
        cancelled.store(false);
        deadline = Clock::now() + std::chrono::seconds(8);
        try
        {
            worker = std::thread([this, by = deadline]
            {
                auto outcome = fetch(by);
                std::scoped_lock lock(requestMutex);
                reading.reset();
                finished = std::move(outcome);
            });
        }
        catch (const std::system_error&)
        {
            state = State::failed;
        }
    }

    void cancel()
    {
        cancelled.store(true);
        std::scoped_lock lock(requestMutex);
        if (reading != nullptr) reading->cancel();
    }

    Outcome fetch(Clock::time_point by)
    {
        ConnectionStop stop(cancelled, by);
        auto stream = std::make_shared<juce::WebInputStream>(juce::URL(endpoint), false);
        stream->withConnectionTimeout(4000).withNumRedirectsToFollow(0).withExtraHeaders(
            "User-Agent: LoudnessControl/" JucePlugin_VersionString "\r\n"
            "Accept: application/vnd.github+json\r\nAccept-Encoding: identity\r\n");
        if (stop.expired() || !stream->connect(&stop) || stop.expired()) return {};
        const auto headers = stream->getResponseHeaders();
        const auto status = stream->getStatusCode();
        if (status == 429 || (status == 403 && (headers["X-RateLimit-Remaining"] == "0" || headers["Retry-After"].isNotEmpty())))
        {
            const auto reset = headers["X-RateLimit-Reset"].getLargeIntValue() - juce::Time::currentTimeMillis() / 1000;
            const auto seconds = juce::jlimit(juce::int64{60}, day / 1000,
                juce::jmax(reset, headers["Retry-After"].getLargeIntValue()));
            return { {}, seconds * 1000, true };
        }
        // GitHub returns 404 for a public repository with only draft or pre-release builds.
        if (status == 404) return { Candidate {}, minute, false };
        if (status != 200) return {};
        const auto expected = stream->getTotalLength();
        if (expected > responseLimit) return {};
        {
            std::scoped_lock lock(requestMutex);
            if (stop.expired()) return {};
            reading = stream;
        }
        juce::MemoryBlock contents;
        char bytes[4096];
        while (!stop.expired())
        {
            const auto count = stream->read(bytes, sizeof(bytes));
            if (count <= 0) break;
            if (contents.getSize() + static_cast<size_t>(count) > responseLimit) return {};
            contents.append(bytes, static_cast<size_t>(count));
        }
        if (stop.expired() || contents.isEmpty() || (expected >= 0 && expected != static_cast<juce::int64>(contents.getSize()))) return {};
        juce::var json;
        if (juce::JSON::parse(contents.toString(), json).failed()) return {};
        return { readRelease(json), minute, false };
    }

    State poll()
    {
        if (!worker.joinable()) return state;
        if (!cancelled.load() && Clock::now() >= deadline) cancel();
        std::optional<Outcome> result;
        {
            std::scoped_lock lock(requestMutex);
            result.swap(finished);
        }
        if (!result) return state;
        worker.join();
        if (result->candidate)
        {
            last = std::move(*result->candidate);
            retryAfter = 0;
            state = State::complete;
        }
        else
        {
            retryAfter = juce::Time::currentTimeMillis() + result->retry;
            state = result->rateLimited ? State::retryLater : State::failed;
        }
        save();
        return state;
    }
};

const char* ReleaseUpdates::formatFor(juce::AudioProcessor::WrapperType wrapper)
{
    switch (wrapper)
    {
        case juce::AudioProcessor::wrapperType_Standalone: return "Standalone";
        case juce::AudioProcessor::wrapperType_VST3: return "VST3";
        case juce::AudioProcessor::wrapperType_AAX: return "AAX";
        default: return nullptr;
    }
}

ReleaseUpdates::ReleaseUpdates() : impl(std::make_unique<Impl>()) {}
ReleaseUpdates::~ReleaseUpdates() = default;

std::shared_ptr<ReleaseUpdates> ReleaseUpdates::forEditor()
{
    // The last editor cancels and joins before the host can unload this module.
    static std::weak_ptr<ReleaseUpdates> shared;
    auto updates = shared.lock();
    if (updates == nullptr)
    {
        updates.reset(new ReleaseUpdates());
        shared = updates;
    }
    updates->poll();
    updates->impl->readSettings();
    updates->impl->start(false);
    return updates;
}

ReleaseUpdates::Consent ReleaseUpdates::consent() const { return impl->preference; }

bool ReleaseUpdates::claimConsentPrompt()
{
    if (impl->prompted || consent() != Consent::undecided) return false;
    impl->prompted = true;
    return true;
}

void ReleaseUpdates::setAutomatic(bool enabled)
{
    impl->preference = enabled ? Consent::on : Consent::off;
    if (impl->directory.createDirectory().wasOk())
        impl->consentFile.replaceWithText(enabled ? "on" : "off");
    if (enabled) impl->start(false);
}

void ReleaseUpdates::checkNow() { impl->readSettings(); impl->start(true); }
ReleaseUpdates::State ReleaseUpdates::poll() { return impl->poll(); }

std::optional<ReleaseUpdates::Update> ReleaseUpdates::availableFor(const char* format) const
{
    static const auto installed = parseTag("v" JucePlugin_VersionString);
    const auto available = parseTag(impl->last.update.tag);
    if (installed && available && *available > *installed && impl->last.formats.contains(format))
        return impl->last.update;
    return {};
}

void ReleaseUpdates::openRelease(const juce::String& tag)
{
    if (parseTag(tag)) juce::URL(releasePage + tag).launchInDefaultBrowser();
}
}
#endif
