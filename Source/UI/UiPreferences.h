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
    static bool simpleGui() { return simpleGuiChoice().load(std::memory_order_relaxed); }

    static void setSimpleGui(bool enabled)
    {
        auto& settings = file();
        settings.reload();
        settings.setValue("simpleGui", enabled);
        settings.saveIfNeeded();
        simpleGuiChoice().store(enabled, std::memory_order_relaxed);
    }

    static constexpr double minimumHistorySeconds = 1.0, maximumHistorySeconds = 10.0;
    static constexpr double defaultHistorySeconds = 7.5;

    static double historySeconds()
    {
        return juce::jlimit(minimumHistorySeconds, maximumHistorySeconds,
                           file().getDoubleValue("historySeconds", defaultHistorySeconds));
    }

    static void setHistorySeconds(double seconds)
    {
        auto& settings = file();
        settings.reload();
        settings.setValue("historySeconds", seconds);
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
        simpleGuiChoice().store(file().getBoolValue("simpleGui", false), std::memory_order_relaxed);
    }

private:
    static std::atomic<bool>& simpleGuiChoice()
    {
        static std::atomic<bool> choice { file().getBoolValue("simpleGui", false) };
        return choice;
    }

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
