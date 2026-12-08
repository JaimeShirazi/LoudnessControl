#pragma once

#include <JuceHeader.h>
#include <atomic>

namespace loudness::ui
{
enum class UiLanguage { system = 1, english };

// User preferences live outside project state. Access from the GUI thread.
class UiPreferences
{
public:
    static bool simpleGui() { return file().getBoolValue("simpleGui", false); }

    static void setSimpleGui(bool enabled)
    {
        auto& settings = file();
        settings.reload();
        settings.setValue("simpleGui", enabled);
        settings.saveIfNeeded();
    }

    static double guiScale() { return file().getDoubleValue("guiScale", 1.0); }

    static void setGuiScale(double scale)
    {
        auto& settings = file();
        settings.reload();
        settings.setValue("guiScale", scale);
        settings.saveIfNeeded();
    }

    static UiLanguage language() { return languageChoice().load(std::memory_order_relaxed); }

    static void setLanguage(UiLanguage choice)
    {
        if (choice != UiLanguage::system && choice != UiLanguage::english) return;
        auto& settings = file();
        settings.reload();
        settings.setValue("language", choice == UiLanguage::english ? "en" : "system");
        settings.saveIfNeeded();
        languageChoice().store(choice, std::memory_order_relaxed);
    }

    static void refresh()
    {
        file().reload();
        languageChoice().store(readLanguage(), std::memory_order_relaxed);
    }

private:
    static UiLanguage readLanguage()
    {
        return file().getValue("language") == "en" ? UiLanguage::english : UiLanguage::system;
    }

    static std::atomic<UiLanguage>& languageChoice()
    {
        static std::atomic<UiLanguage> choice { readLanguage() };
        return choice;
    }

    static juce::PropertiesFile& file()
    {
        static juce::InterProcessLock lock { "LoudnessControl UI preferences" };
        static juce::PropertiesFile settings([](juce::InterProcessLock& fileLock)
        {
            juce::PropertiesFile::Options options;
            options.applicationName = "LoudnessControl";
            options.filenameSuffix = "settings";
            options.osxLibrarySubFolder = "Application Support";
            options.commonToAllUsers = false;
            options.millisecondsBeforeSaving = -1;
            options.processLock = &fileLock;
            return options;
        }(lock));
        return settings;
    }
};
}
