#pragma once

#include <JuceHeader.h>

#if JUCE_WINDOWS || JUCE_MAC
#include <memory>
#include <optional>

namespace loudness::ui
{
// All public methods are called by desktop editors on the message thread.
class ReleaseUpdates
{
public:
    enum class Consent { undecided, off, on };
    enum class State { idle, checking, complete, failed, retryLater };
    struct Update { juce::String tag; juce::StringArray notes; };

    static const char* formatFor(juce::AudioProcessor::WrapperType);
    static std::shared_ptr<ReleaseUpdates> forEditor();
    ~ReleaseUpdates();

    Consent consent() const;
    bool claimConsentPrompt();
    void setAutomatic(bool);
    void checkNow();
    State poll();
    std::optional<Update> availableFor(const char* format) const;
    static void openRelease(const juce::String& tag);

private:
    ReleaseUpdates();
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
#endif
