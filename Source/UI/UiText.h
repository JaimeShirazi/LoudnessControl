#pragma once

#include "UiPreferences.h"

namespace loudness::ui
{
namespace text
{
    inline constexpr auto target = "Target";
    inline constexpr auto speed = "Speed";
    inline constexpr auto downward = "Downward";
    inline constexpr auto upward = "Upward";
    inline constexpr auto threshold = "Threshold";
    inline constexpr auto pregain = "Pregain";
    inline constexpr auto limit = "Limit";
    inline constexpr auto quietGain = "Gain";
    inline constexpr auto compress = "Compression";
    inline constexpr auto spatial = "Spatial";
    inline constexpr auto tonal = "Tonal";
    inline constexpr auto algorithm = "Algorithm";
    inline constexpr auto balance = "Balance";
    inline constexpr auto silence = "Silence";
    inline constexpr auto io = "I/O";
    inline constexpr auto downwardSpeed = "Downward speed";
    inline constexpr auto upwardSpeed = "Upward speed";
    inline constexpr auto enableAudio = "Enable Loudness Control";
    inline constexpr auto delta = "Delta";
    inline constexpr auto legacyMode = "Legacy DSP";
    inline constexpr auto showTooltips = "Show tooltips";
    inline constexpr auto settings = "Settings";
   #if JUCE_WINDOWS || JUCE_MAC
    inline constexpr auto updateAvailable = "Update available";
    inline constexpr auto update = "Update";
    inline constexpr auto clickToUpdate = "Click to update";
    inline constexpr auto newVersionFormat = "New Version: {version}";
    inline constexpr auto promptForUpdates = "Check GitHub for updates automatically? This can be changed later in settings.";
    inline constexpr auto enableUpdates = "Yes";
    inline constexpr auto skipUpdates = "No";
    inline constexpr auto automaticUpdates = "Automatic checks on GitHub";
    inline constexpr auto checkNow = "Check now";
    inline constexpr auto checkingUpdates = "Checking GitHub...";
    inline constexpr auto noUpdate = "No newer installer for this format.";
    inline constexpr auto checkFailed = "Could not check GitHub.";
    inline constexpr auto retryUpdate = "Try again later.";
   #endif
    inline constexpr auto presets = "Presets";
    inline constexpr auto previousPreset = "Load the previous preset";
    inline constexpr auto nextPreset = "Load the next preset";
    inline constexpr auto factoryPresets = "Factory";
    inline constexpr auto userPresets = "User";
    inline constexpr auto presetName = "Preset name";
    inline constexpr auto createPreset = "Create New Preset";
    inline constexpr auto cancelPresetName = "Cancel";
    inline constexpr auto presetGentlePolish = "Gentle Polish";
    inline constexpr auto presetUnifyClips = "Unify Clips";
    inline constexpr auto presetFullySmashed = "Fully Smashed";
    inline constexpr auto presetSafeguard = "Safeguard";
    inline constexpr auto presetBalancer = "Balancer";
    inline constexpr auto presetBasicVoice = "Basic Voice";
    inline constexpr auto overwritePreset = "Overwrite with current settings";
    inline constexpr auto renamePreset = "Rename";
    inline constexpr auto confirmRename = "OK";
   #if JUCE_WINDOWS
    inline constexpr auto deletePreset = "Move to Recycle Bin";
   #elif JUCE_MAC
    inline constexpr auto deletePreset = "Move to Trash";
   #else
    inline constexpr auto deletePreset = "Delete";
   #endif
    inline constexpr auto presetLoadError = "This preset could not be opened.";
    inline constexpr auto presetSaveError = "The preset could not be saved.";
    inline constexpr auto presetTrashError = "The preset could not be moved to the Recycle Bin.";
    inline constexpr auto presetNameExists = "A preset already has that name.";
    inline constexpr auto presetNameRequired = "Enter a preset name.";
    inline constexpr auto virtualMic = "Virtual Mic";
    inline constexpr auto virtualMicPreview = "Enable the standalone virtual microphone.";
    inline constexpr auto virtualMicLatencyHelp = "Estimated delay from microphone input to virtual microphone output.";
    inline constexpr auto preview = "Preview";
    inline constexpr auto previewHelp = "Monitor the processed microphone through the current output device. Use headphones to avoid feedback.";
    inline constexpr auto inputDevice = "Input device";
    inline constexpr auto noInputDevices = "No input devices found";
    inline constexpr auto latencyUnavailable = "--";
    inline constexpr auto latencyFormat = "~{ms} ms";
    inline constexpr auto generateBandwidth = "Generate missing bandwidth";
    inline constexpr auto enableSilence = "Enable silence threshold";
    inline constexpr auto linkSilence = "Link silence compression to upward compression";
    inline constexpr auto enableLimiter = "Enable limiter";
    inline constexpr auto latestPrevious = " (Latest, previously used)";
    inline constexpr auto latest = " (Latest)";
    inline constexpr auto previous = " (Previously used)";
    inline constexpr auto uiScale = "GUI Scale";
    inline constexpr auto gui = "GUI";
    inline constexpr auto history = "History";
    inline constexpr auto scale = "Scale";
    inline constexpr auto simple = "Simple";
    inline constexpr auto dspVersion = "DSP version";
    inline constexpr auto thisInstance = "This instance";
    inline constexpr auto allInstances = "All instances for this user";
    inline constexpr auto simpleGui = "Simple GUI";
    inline constexpr auto reportIssues = "If you experience any issues, report them on GitHub or email {email}";
    inline constexpr auto done = "Done";
    inline constexpr auto revert = "Revert";
    inline constexpr auto copyTimings = "Copy timings";
    inline constexpr auto waitingInputOrPlayback = "Waiting for input or playback";
    inline constexpr auto learnPregain = "Learn input loudness";
    inline constexpr auto presetLearningTipTitle = "Learn Feature";
    inline constexpr auto presetLearningTipBody = "Play your desired audio while learning to calibrate for this preset.";
    inline constexpr auto learningPregain = "Learning...";
    inline constexpr auto stopLearning = "Press again to stop.";
    inline constexpr auto learningVolumeWarning = "Volume may greatly increase";
    inline constexpr auto silenceFound = "Silence Found";
    inline constexpr auto silenceSuggestion = "{threshold} LUFS threshold suggested.";
    inline constexpr auto acceptSilence = "Accept";
    inline constexpr auto dismissSilence = "Dismiss";
    inline constexpr auto right = "Right";
    inline constexpr auto left = "Left";
    inline constexpr auto language = "Language";
    inline constexpr auto sameAsSystem = "Same as system";
    inline constexpr auto shared = "Shared";
    inline constexpr auto input = "Input";
    inline constexpr auto sidechain = "Sidechain";
    inline constexpr auto output = "Output";
    inline constexpr auto splitControl = "Split {control}";
    inline constexpr auto controlValue = "{control} value";
    inline constexpr auto powerHelp = "Enable Loudness Control. Switch off to hear the dry signal.";
    inline constexpr auto legacyHelp = "This instance was added with an older version of Loudness Control. Click to switch to a newer sound engine, which may sound different.";
}

UiLanguage resolvedUiLanguage(UiLanguage choice);
juce::String tr(const char* source, UiLanguage language);

inline juce::String tr(const char* source)
{
    return tr(source, resolvedUiLanguage(UiPreferences::language()));
}

inline juce::String trControl(const char* source, const juce::String& control)
{
    return tr(source).replace("{control}", control);
}
}
