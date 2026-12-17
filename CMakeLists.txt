cmake_minimum_required(VERSION 3.22)

project(LoudnessControl VERSION 0.2.1 LANGUAGES C CXX)

# C++17 baseline; JUCE module targets raise the minimum if required.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# A single, pinned JUCE source tree. No system installation or fallback.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    message(FATAL_ERROR "JUCE submodule missing. Run git submodule update --init --recursive from the repository root.")
endif()
add_subdirectory(JUCE EXCLUDE_FROM_ALL)

# Use a cache variable so each platform can choose its wrappers.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(_default_formats AUv3 Standalone)
elseif(APPLE)
    set(_default_formats VST3 AU AAX Standalone)
    if(CMAKE_GENERATOR STREQUAL "Xcode")
        list(APPEND _default_formats AUv3)
    endif()
elseif(WIN32)
    set(_default_formats VST3 AAX Standalone)
else()
    set(_default_formats VST3)
endif()
set(LOUDNESS_FORMATS "${_default_formats}" CACHE STRING "Semicolon-separated JUCE plugin formats")
option(LOUDNESS_COPY_PLUGIN_AFTER_BUILD "Copy plugins into host search directories after building" OFF)

# Use the VST3 and AAX SDKs bundled with the pinned JUCE submodule.

# The .jucer explicitly sets a filename without spaces for Visual Studio only.
# PLUGIN_NAME stays unchanged regardless of the physical filename.
if(WIN32)
    set(_product_name "LoudnessControl")
else()
    set(_product_name "Loudness Control")
endif()

# Identifiers verified against the supplied JuceLibraryCode/JucePluginDefines.h.
set(LOUDNESS_BUNDLE_ID "com.JaimeShirazi.LoudnessControl" CACHE STRING "Plugin bundle identifier")
set(LOUDNESS_AAX_IDENTIFIER "${LOUDNESS_BUNDLE_ID}" CACHE STRING "AAX identifier")

set(_app_icon "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Branding/AppIcon.png")
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(_app_icon "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Branding/AppIcon-iPadOS.png")
    set(LOUDNESS_IPADOS_BUILD_VERSION "" CACHE STRING "Optional iPad App Store build number")
    set(LOUDNESS_IPADOS_ASSETS "" CACHE PATH "Optional Xcode asset catalog for the iPad app")
    set(_ipados_args TARGETED_DEVICE_FAMILY "2")
    if(LOUDNESS_IPADOS_BUILD_VERSION)
        list(APPEND _ipados_args BUILD_VERSION "${LOUDNESS_IPADOS_BUILD_VERSION}")
    endif()
    if(LOUDNESS_IPADOS_ASSETS)
        list(APPEND _ipados_args CUSTOM_XCASSETS_FOLDER "${LOUDNESS_IPADOS_ASSETS}")
    endif()
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_app_icon}")

set(_language_dir "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Languages")
file(GLOB _language_files LIST_DIRECTORIES false CONFIGURE_DEPENDS "${_language_dir}/*.lang")
set(_english_catalog "${_language_dir}/en.lang")
list(REMOVE_ITEM _language_files "${_english_catalog}")
list(PREPEND _language_files "${_english_catalog}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_english_catalog}")
file(STRINGS "${_english_catalog}" _microphone_permission
     REGEX "^ui[.]microphonePermission=.+" ENCODING UTF-8 LIMIT_COUNT 1)
if(NOT _microphone_permission)
    message(FATAL_ERROR "Resources/Languages/en.lang must define ui.microphonePermission.")
endif()
string(REGEX REPLACE "^ui[.]microphonePermission=" "" _microphone_permission "${_microphone_permission}")

juce_add_plugin(LoudnessControl
    VERSION ${PROJECT_VERSION}
    ${_ipados_args}
    COMPANY_NAME "Jaime Shirazi"
    COMPANY_WEBSITE "https://jaimeshirazi.com"
    COMPANY_EMAIL "jaimeshiraziinquiries@gmail.com"
    PRODUCT_NAME "${_product_name}"
    PLUGIN_NAME "Loudness Control"
    DESCRIPTION "Loudness Control"
    ICON_BIG "${_app_icon}"
    BUNDLE_ID "${LOUDNESS_BUNDLE_ID}"
    AAX_IDENTIFIER "${LOUDNESS_AAX_IDENTIFIER}"
    PLUGIN_MANUFACTURER_CODE Jsap
    PLUGIN_CODE LdCt
    FORMATS ${LOUDNESS_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Dynamics
    AAX_CATEGORY Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect
    AU_EXPORT_PREFIX LoudnessControlAU
    NEEDS_CURL TRUE
    NEEDS_WEB_BROWSER TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "${_microphone_permission}"
    COPY_PLUGIN_AFTER_BUILD ${LOUDNESS_COPY_PLUGIN_AFTER_BUILD}
)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND TARGET LoudnessControl_Standalone)
    include(cmake/Notices.cmake)
    set(_notices_dir "${CMAKE_CURRENT_BINARY_DIR}/DistributionNotices")
    loudness_write_notices("${_notices_dir}" "${LOUDNESS_FORMATS}")
    juce_add_bundle_resources_directory(LoudnessControl_Standalone "${_notices_dir}")
endif()

# Match all files currently registered in LoudnessControl.jucer.
# Add new .cpp/.h files here as development continues.
set(LOUDNESS_DSP_SOURCES
    Source/DSP/AudioEngine.h
    Source/DSP/AudioEngine.cpp
    Source/DSP/DspTuning.h
    Source/DSP/DspSupport.h
    Source/DSP/LoudnessLeveller.h
    Source/DSP/LoudnessLeveller.cpp
    Source/DSP/PregainLearner.h
    Source/DSP/SilenceLearner.h
    Source/DSP/PeakLimiter.h
    Source/DSP/PeakLimiter.cpp
    Source/DSP/SpectralLoudness.h
    Source/DSP/SpectralLoudness.cpp
    Source/DSP/SpectralBalance.h
    Source/DSP/SpectralBalance.cpp
    Source/DSP/TonalExpansion.h
    Source/DSP/TonalExpansion.cpp
    Source/DSP/HarmonicTracker.h
    Source/DSP/HarmonicTracker.cpp
    Source/DSP/OutputHistoryMeter.h
    Source/DSP/HistoryQueue.h
    Source/DSP/PerformanceTrace.h
)
set(LOUDNESS_SOURCES
    ${LOUDNESS_DSP_SOURCES}
    Source/UI/AnchoredBubble.h
    Source/UI/ControlHelp.h
    Source/UI/ControlGroup.h
    Source/UI/GroupBase.h
    Source/UI/HistoryData.h
    Source/UI/HistoryView.h
    Source/UI/LayoutScale.h
    Source/UI/LoudnessEditorView.h
    Source/UI/SettingsOverlay.h
    Source/UI/TitleGroup.h
    Source/UI/UiCommon.h
    Source/UI/UiText.cpp
    Source/UI/ControlHelpText.h
    Source/UI/RadialArc.h
    Source/UI/ValueDial.h
    Source/Parameters.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
)
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND LOUDNESS_SOURCES Source/UI/ReleaseUpdates.cpp Source/UI/ReleaseUpdates.h)
endif()
target_sources(LoudnessControl PRIVATE ${LOUDNESS_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/Source" PREFIX Source FILES ${LOUDNESS_SOURCES})

set(_font_dir "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Fonts")
set(_font_sources
    M_PLUS_1/MPLUS1-Medium.ttf
    Noto_Sans_SC/NotoSansSC-Medium.ttf
    Syncopate/Syncopate-Bold.ttf
    Syncopate/Syncopate-Regular.ttf
    Major_Mono_Display/MajorMonoDisplay-Regular.ttf
)
option(LOUDNESS_REGENERATE_FONT_SUBSETS "Regenerate embedded font subsets with Python and FontTools" OFF)
set(_font_subset_dir "${_font_dir}/Subsets")
if(LOUDNESS_REGENERATE_FONT_SUBSETS)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(_font_subset_dir "${CMAKE_CURRENT_BINARY_DIR}/FontSubsets")
endif()
foreach(_font IN LISTS _font_sources)
    get_filename_component(_font_name "${_font}" NAME)
    list(APPEND _font_subsets "${_font_subset_dir}/${_font_name}")
endforeach()
if(LOUDNESS_REGENERATE_FONT_SUBSETS)
    list(TRANSFORM _font_sources PREPEND "${_font_dir}/")
    add_custom_command(OUTPUT ${_font_subsets}
        COMMAND "${Python3_EXECUTABLE}" "${_font_dir}/subset_fonts.py" --output-dir "${_font_subset_dir}"
        DEPENDS "${_font_dir}/subset_fonts.py" "${_font_dir}/Baumans/Baumans-Regular.ttf"
                ${_language_files} ${_font_sources}
        VERBATIM
    )
endif()

# Preserve the BinaryData namespace and all licence resources.
juce_add_binary_data(LoudnessControlResources
    NAMESPACE BinaryData
    HEADER_NAME BinaryData.h
    SOURCES
        Resources/Fonts/Baumans/Baumans-Regular.ttf
        Resources/Fonts/Baumans/OFL.txt
        Resources/Fonts/Major_Mono_Display/OFL.txt
        Resources/Fonts/Syncopate/LICENSE.txt
        Resources/Fonts/M_PLUS_1/OFL.txt
        Resources/Fonts/Noto_Sans_SC/OFL.txt
        ${_font_subsets}
        ${_language_files}
        "Resources/Presets/Gentle Polish.xml"
        "Resources/Presets/Unify Clips.xml"
        "Resources/Presets/Fully Smashed.xml"
        Resources/Presets/Safeguard.xml
        Resources/Presets/Balancer.xml
        "Resources/Presets/Basic Voice.xml"
)

# juce_add_plugin supplies juce_audio_plugin_client for the format wrappers.
# Other JUCE modules are carried across from the Projucer project.
target_link_libraries(LoudnessControl PRIVATE
    LoudnessControlResources
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_processors_headless
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
)

if(MSVC)
    target_compile_options(LoudnessControl PRIVATE /utf-8)
endif()

# Preserve explicit JUCE options and avoid importing the JUCE namespace.
target_compile_definitions(LoudnessControl PUBLIC
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    DONT_SET_USING_JUCE_NAMESPACE=1
)

if(WIN32)
    set(LOUDNESS_UPDATE_TEST_REPOSITORY "" CACHE STRING "Public owner/repo for local Windows updater tests")
    if(LOUDNESS_UPDATE_TEST_REPOSITORY)
        if(NOT LOUDNESS_UPDATE_TEST_REPOSITORY MATCHES "^[A-Za-z0-9-]+/[A-Za-z0-9_-][A-Za-z0-9._-]*$")
            message(FATAL_ERROR "Use owner/repo for LOUDNESS_UPDATE_TEST_REPOSITORY.")
        endif()
        target_compile_definitions(LoudnessControl PRIVATE
            LOUDNESS_UPDATE_TEST_REPOSITORY="${LOUDNESS_UPDATE_TEST_REPOSITORY}")
    endif()
endif()

# Keep existing #include <JuceHeader.h> and <BinaryData.h> working.
juce_generate_juce_header(LoudnessControl)

# Build explicitly with --target LoudnessControlCLI in the same desktop tree.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    add_executable(LoudnessControlCLI EXCLUDE_FROM_ALL
        DSPTests/LoudnessControlCLI.cpp
        ${LOUDNESS_DSP_SOURCES}
    )
    set_target_properties(LoudnessControlCLI PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/DSPTests/$<CONFIG>"
    )
    target_link_libraries(LoudnessControlCLI PRIVATE juce::juce_audio_formats)
    target_compile_definitions(LoudnessControlCLI PRIVATE
        LOUDNESS_CLI_DIAGNOSTICS=1
        JUCE_USE_CURL=0
        JUCE_USE_FLAC=0
        JUCE_USE_OGGVORBIS=0
        JUCE_USE_OPUS=0
        JUCE_USE_MP3AUDIOFORMAT=0
        JUCE_USE_WINDOWS_MEDIA_FORMAT=0
    )
    if(MINGW)
        target_link_options(LoudnessControlCLI PRIVATE -municode)
    endif()
endif()
