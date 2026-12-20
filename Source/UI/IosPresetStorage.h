#pragma once

#if JUCE_IOS && defined(LOUDNESS_PRESET_APP_GROUP)

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace loudness::ui
{
class PresetWriteLock
{
public:
    explicit PresetWriteLock(const juce::File& sharedFolder)
    {
        if (sharedFolder == juce::File()) return;
        locked = false;
        if (sharedFolder.createDirectory().failed()) return;
        descriptor = ::open(sharedFolder.getChildFile(".presets.lock").getFullPathName().toRawUTF8(),
                            O_CREAT | O_RDWR, 0600);
        locked = descriptor >= 0 && ::flock(descriptor, LOCK_EX | LOCK_NB) == 0;
    }

    ~PresetWriteLock()
    {
        if (descriptor >= 0) ::close(descriptor);
    }

    explicit operator bool() const noexcept { return locked; }

private:
    int descriptor = -1;
    bool locked = true;
    JUCE_DECLARE_NON_COPYABLE(PresetWriteLock)
};

inline juce::File sharedPresetFolder()
{
    const auto container = juce::File::getContainerForSecurityApplicationGroupIdentifier(LOUDNESS_PRESET_APP_GROUP);
    return container == juce::File() ? juce::File() : container.getChildFile("Presets");
}

// Each sandbox keeps its original files and a marker once its presets have been copied.
inline bool migrateLocalPresets(const juce::File& local, const juce::File& shared)
{
    if (shared == juce::File() || !local.isDirectory()) return true;
    const auto marker = local.getChildFile(".shared-presets-migrated");
    if (marker.existsAsFile()) return true;
    const PresetWriteLock lock(shared);
    if (!lock) return false;
    if (marker.existsAsFile()) return true;

    for (const auto& source : local.findChildFiles(juce::File::findFiles, true, "*.xml", juce::File::FollowSymlinks::no))
    {
        if (source.isSymbolicLink()) continue;
        const auto data = source.loadFileAsString();
        if (data.isEmpty()) return false;
        const auto original = shared.getChildFile(source.getRelativePathFrom(local));
        if (original.getParentDirectory().createDirectory().failed()) return false;
        auto destination = original;
        for (int suffix = 2; destination.exists(); ++suffix)
        {
            if (destination.existsAsFile() && !destination.isSymbolicLink() && destination.loadFileAsString() == data)
                break;
            destination = original.getSiblingFile(original.getFileNameWithoutExtension()
                + " (" + juce::String(suffix) + ")" + original.getFileExtension());
        }
        if (!destination.exists() && !destination.replaceWithText(data)) return false;
    }
    return marker.create().wasOk();
}
}

#endif
