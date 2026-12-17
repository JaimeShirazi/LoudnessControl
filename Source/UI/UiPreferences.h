#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <vector>

namespace loudness::ui
{
enum class UiLanguage { system = 1 };

struct LanguageOption
{
    UiLanguage id;
    juce::String code, nativeName, font;
    juce::StringArray systemLocales;
    bool wrapByCharacter;
};

const std::vector<LanguageOption>& languageOptions();
const LanguageOption* languageOption(UiLanguage);

// User preferences live outside project state. Access from the GUI thread.
class UiPreferences
{
public:
    static unsigned revision() noexcept { return guiRevision; }
    static bool simpleGui() { return simpleGuiChoice().load(std::memory_order_relaxed); }

    static constexpr double minimumHistorySeconds = 1.0, maximumHistorySeconds = 10.0;
    static constexpr double defaultHistorySeconds = 7.5;

    static double historySeconds()
    {
        return juce::jlimit(minimumHistorySeconds, maximumHistorySeconds,
                           file().getDoubleValue("historySeconds", defaultHistorySeconds));
    }

    static double guiScale() { return file().getDoubleValue("guiScale", 1.0); }

    static UiLanguage language() { return languageChoice().load(std::memory_order_relaxed); }

    static bool presetLearningTipDismissed()
    {
        auto& settings = file();
        if (!settings.getBoolValue(presetLearningTipKey) && !settings.needsToBeSaved()) settings.reload();
        return settings.getBoolValue(presetLearningTipKey);
    }

    static void dismissPresetLearningTip()
    {
        auto& settings = file();
        if (!settings.needsToBeSaved()) settings.reload();
        settings.setValue(presetLearningTipKey, true);
        settings.saveIfNeeded();
    }

    struct GuiSettings
    {
        double scale, history;
        bool simple;
        UiLanguage language;
    };

    static GuiSettings readGuiSettings()
    {
        return { guiScale(), historySeconds(), simpleGui(), language() };
    }

    static void saveGuiSettings(const GuiSettings& baseline, const GuiSettings& edited, bool persist = true)
    {
        auto& settings = file();
        if (persist && !settings.needsToBeSaved()) settings.reload();
        if (baseline.scale != edited.scale) settings.setValue("guiScale", edited.scale);
        if (baseline.history != edited.history) settings.setValue("historySeconds", edited.history);
        if (baseline.simple != edited.simple) settings.setValue("simpleGui", edited.simple);
        if (baseline.language != edited.language)
        {
            const auto* option = languageOption(edited.language);
            settings.setValue("language", option != nullptr ? option->code : juce::String("system"));
        }
        if (persist) settings.saveIfNeeded();
        updateCachedPreferences();
    }

    static void flushGuiSettings() { file().saveIfNeeded(); }

    static void refresh()
    {
        if (!file().needsToBeSaved()) file().reload();
        updateCachedPreferences();
    }

private:
    static constexpr auto presetLearningTipKey = "presetLearningTipDismissed";
    inline static unsigned guiRevision = 1; // Settings refreshes and editor timers run on the GUI thread.

    static void updateCachedPreferences()
    {
        languageChoice().store(readLanguage(), std::memory_order_relaxed);
        simpleGuiChoice().store(file().getBoolValue("simpleGui", false), std::memory_order_relaxed);
        ++guiRevision;
    }

    static std::atomic<bool>& simpleGuiChoice()
    {
        static std::atomic<bool> choice { file().getBoolValue("simpleGui", false) };
        return choice;
    }

    static UiLanguage readLanguage()
    {
        const auto code = file().getValue("language");
        if (code.isNotEmpty() && code != "system")
            for (const auto& option : languageOptions())
                if (code.equalsIgnoreCase(option.code)) return option.id;
        return UiLanguage::system;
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
