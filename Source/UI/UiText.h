#pragma once

#include "UiPreferences.h"

namespace loudness::ui
{
namespace text
{
    inline constexpr auto target = "ui.target";
    inline constexpr auto speed = "ui.speed";
    inline constexpr auto downward = "ui.downward";
    inline constexpr auto upward = "ui.upward";
    inline constexpr auto threshold = "ui.threshold";
    inline constexpr auto pregain = "ui.pregain";
    inline constexpr auto limit = "ui.limit";
    inline constexpr auto quietGain = "ui.quietGain";
    inline constexpr auto compress = "ui.compress";
    inline constexpr auto spatial = "ui.spatial";
    inline constexpr auto tonal = "ui.tonal";
    inline constexpr auto algorithm = "ui.algorithm";
    inline constexpr auto balance = "ui.balance";
    inline constexpr auto silence = "ui.silence";
    inline constexpr auto io = "ui.io";
    inline constexpr auto downwardSpeed = "ui.downwardSpeed";
    inline constexpr auto upwardSpeed = "ui.upwardSpeed";
    inline constexpr auto enableAudio = "ui.enableAudio";
    inline constexpr auto delta = "ui.delta";
    inline constexpr auto legacyMode = "ui.legacyMode";
    inline constexpr auto showTooltips = "ui.showTooltips";
    inline constexpr auto settings = "ui.settings";
   #if JUCE_WINDOWS || JUCE_MAC
    inline constexpr auto updateAvailable = "ui.updateAvailable";
    inline constexpr auto update = "ui.update";
    inline constexpr auto clickToUpdate = "ui.clickToUpdate";
    inline constexpr auto newVersionFormat = "ui.newVersionFormat";
    inline constexpr auto promptForUpdates = "ui.promptForUpdates";
    inline constexpr auto enableUpdates = "ui.enableUpdates";
    inline constexpr auto skipUpdates = "ui.skipUpdates";
    inline constexpr auto automaticUpdates = "ui.automaticUpdates";
    inline constexpr auto checkNow = "ui.checkNow";
    inline constexpr auto checkingUpdates = "ui.checkingUpdates";
    inline constexpr auto noUpdate = "ui.noUpdate";
    inline constexpr auto checkFailed = "ui.checkFailed";
    inline constexpr auto retryUpdate = "ui.retryUpdate";
   #endif
    inline constexpr auto presets = "ui.presets";
    inline constexpr auto previousPreset = "ui.previousPreset";
    inline constexpr auto nextPreset = "ui.nextPreset";
    inline constexpr auto factoryPresets = "ui.factoryPresets";
    inline constexpr auto userPresets = "ui.userPresets";
    inline constexpr auto presetName = "ui.presetName";
    inline constexpr auto createPreset = "ui.createPreset";
    inline constexpr auto cancelPresetName = "ui.cancelPresetName";
    inline constexpr auto presetGentlePolish = "ui.presetGentlePolish";
    inline constexpr auto presetUnifyClips = "ui.presetUnifyClips";
    inline constexpr auto presetFullySmashed = "ui.presetFullySmashed";
    inline constexpr auto presetSafeguard = "ui.presetSafeguard";
    inline constexpr auto presetBalancer = "ui.presetBalancer";
    inline constexpr auto presetBasicVoice = "ui.presetBasicVoice";
    inline constexpr auto overwritePreset = "ui.overwritePreset";
    inline constexpr auto renamePreset = "ui.renamePreset";
    inline constexpr auto confirmRename = "ui.confirmRename";
   #if JUCE_WINDOWS
    inline constexpr auto deletePreset = "ui.deletePresetWindows";
   #elif JUCE_MAC
    inline constexpr auto deletePreset = "ui.deletePresetMac";
   #else
    inline constexpr auto deletePreset = "ui.deletePresetOther";
   #endif
    inline constexpr auto presetLoadError = "ui.presetLoadError";
    inline constexpr auto presetSaveError = "ui.presetSaveError";
    inline constexpr auto presetTrashError = "ui.presetTrashError";
    inline constexpr auto presetNameExists = "ui.presetNameExists";
    inline constexpr auto presetNameRequired = "ui.presetNameRequired";
    inline constexpr auto virtualMic = "ui.virtualMic";
    inline constexpr auto virtualMicPreview = "ui.virtualMicPreview";
    inline constexpr auto virtualMicLatencyHelp = "ui.virtualMicLatencyHelp";
    inline constexpr auto preview = "ui.preview";
    inline constexpr auto previewHelp = "ui.previewHelp";
    inline constexpr auto inputDevice = "ui.inputDevice";
    inline constexpr auto noInputDevices = "ui.noInputDevices";
    inline constexpr auto latencyUnavailable = "ui.latencyUnavailable";
    inline constexpr auto latencyFormat = "ui.latencyFormat";
    inline constexpr auto generateBandwidth = "ui.generateBandwidth";
    inline constexpr auto enableSilence = "ui.enableSilence";
    inline constexpr auto linkSilence = "ui.linkSilence";
    inline constexpr auto enableLimiter = "ui.enableLimiter";
    inline constexpr auto latestPrevious = "ui.latestPrevious";
    inline constexpr auto latest = "ui.latest";
    inline constexpr auto previous = "ui.previous";
    inline constexpr auto uiScale = "ui.uiScale";
    inline constexpr auto gui = "ui.gui";
    inline constexpr auto history = "ui.history";
    inline constexpr auto scale = "ui.scale";
    inline constexpr auto simple = "ui.simple";
    inline constexpr auto dspVersion = "ui.dspVersion";
    inline constexpr auto thisInstance = "ui.thisInstance";
    inline constexpr auto allInstances = "ui.allInstances";
    inline constexpr auto simpleGui = "ui.simpleGui";
    inline constexpr auto reportIssues = "ui.reportIssues";
    inline constexpr auto done = "ui.done";
    inline constexpr auto revert = "ui.revert";
    inline constexpr auto copyTimings = "ui.copyTimings";
    inline constexpr auto waitingInputOrPlayback = "ui.waitingInputOrPlayback";
    inline constexpr auto learnPregain = "ui.learnPregain";
    inline constexpr auto presetLearningTipTitle = "ui.presetLearningTipTitle";
    inline constexpr auto presetLearningTipBody = "ui.presetLearningTipBody";
    inline constexpr auto learningPregain = "ui.learningPregain";
    inline constexpr auto stopLearning = "ui.stopLearning";
    inline constexpr auto learningVolumeWarning = "ui.learningVolumeWarning";
    inline constexpr auto silenceFound = "ui.silenceFound";
    inline constexpr auto silenceSuggestion = "ui.silenceSuggestion";
    inline constexpr auto acceptSilence = "ui.acceptSilence";
    inline constexpr auto dismissSilence = "ui.dismissSilence";
    inline constexpr auto right = "ui.right";
    inline constexpr auto left = "ui.left";
    inline constexpr auto language = "ui.language";
    inline constexpr auto sameAsSystem = "ui.sameAsSystem";
    inline constexpr auto shared = "ui.shared";
    inline constexpr auto input = "ui.input";
    inline constexpr auto sidechain = "ui.sidechain";
    inline constexpr auto output = "ui.output";
    inline constexpr auto splitControl = "ui.splitControl";
    inline constexpr auto controlValue = "ui.controlValue";
    inline constexpr auto powerHelp = "ui.powerHelp";
    inline constexpr auto legacyHelp = "ui.legacyHelp";
    inline constexpr auto productTitle = "ui.productTitle";
    inline constexpr auto versionFormat = "ui.versionFormat";
    inline constexpr auto copyrightNotice = "ui.copyrightNotice";
    inline constexpr auto dropdownTitleFormat = "ui.dropdownTitleFormat";
    inline constexpr auto createPresetFormat = "ui.createPresetFormat";
    inline constexpr auto learningWarningFormat = "ui.learningWarningFormat";
    inline constexpr auto percentFormat = "ui.percentFormat";
    inline constexpr auto stereoShiftFormat = "ui.stereoShiftFormat";
    inline constexpr auto widthUnavailable = "ui.widthUnavailable";
    inline constexpr auto secondsFormat = "ui.secondsFormat";
    inline constexpr auto frequencyHzFormat = "ui.frequencyHzFormat";
    inline constexpr auto frequencyKhzFormat = "ui.frequencyKhzFormat";
    inline constexpr auto decibelsFormat = "ui.decibelsFormat";
}

UiLanguage resolvedUiLanguage(UiLanguage choice);
bool wrapUiTextByCharacter();
juce::String tr(const char* key, UiLanguage language);

inline juce::String tr(const char* key)
{
    return tr(key, resolvedUiLanguage(UiPreferences::language()));
}

inline juce::String trControl(const char* source, const juce::String& control)
{
    return tr(source).replace("{control}", control);
}

inline juce::String trValue(const char* key, const juce::String& value)
{
    return tr(key).replace("{value}", value);
}

inline juce::String trUnit(const char* symbol)
{
    return tr(("unit." + juce::String(symbol)).toRawUTF8());
}
}
