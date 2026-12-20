function(loudness_write_notices output_dir formats)
    cmake_parse_arguments(PARSE_ARGV 2 notice "DEPENDENCIES_ONLY" "" "")
    if(NOT notice_DEPENDENCIES_ONLY AND NOT LOUDNESS_SOURCE_URL)
        message(FATAL_ERROR "LOUDNESS_SOURCE_URL must be specified to comply with GPLv3/AGPLv3 distribution requirements.")
    endif()

    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    file(MAKE_DIRECTORY "${output_dir}")
    set(notices "${output_dir}/LoudnessControl-Notices.txt")
    string(ASCII 239 187 191 bom)
    if(notice_DEPENDENCIES_ONLY)
        file(WRITE "${notices}" "${bom}Loudness Control third-party notices\n")
    else()
        file(WRITE "${notices}" "${bom}Loudness Control distribution notices\n\nLoudness Control project code is distributed under the GNU General Public License, version 3.\n\nJUCE Framework modules are used under the GNU Affero General Public License, version 3.\n\nThese components are combined and distributed in accordance with section 13 of the GPLv3 and AGPLv3. Each component retains its applicable licence.\n\nBoth full licence texts and the applicable dependency notices are included below.\n")
        file(APPEND "${notices}" "\nCorresponding source for this release:\n${LOUDNESS_SOURCE_URL}\n")
    endif()
    file(APPEND "${notices}" "\nSome interface icons are adapted from Google's Material Symbols and are licensed under the Apache License 2.0. The full Apache-2.0 text appears below.\nhttps://github.com/google/material-design-icons\n")
    file(APPEND "${notices}" "\nThe embedded text, Japanese, Simplified Chinese, heading and version fonts are renamed subsets of Baumans, M PLUS 1, Noto Sans SC, Syncopate and Major Mono Display, respectively. The original font notices and licences appear below.\n")
    set(texts
        "JUCE/modules/juce_audio_formats/codecs/flac/Flac Licence.txt"
        JUCE/modules/juce_audio_formats/codecs/ogg/COPYING
        JUCE/modules/juce_audio_formats/codecs/vorbis/COPYING
        JUCE/modules/juce_audio_formats/codecs/opus/opus/COPYING
        JUCE/modules/juce_audio_formats/codecs/opus/libopusenc/COPYING
        JUCE/modules/juce_audio_formats/codecs/opus/opusfile/COPYING
        JUCE/modules/juce_core/zip/zlib/LICENSE
        JUCE/modules/juce_graphics/drawables/lunasvg/LICENSE
        JUCE/modules/juce_graphics/drawables/lunasvg/plutovg/LICENSE
        JUCE/modules/juce_graphics/fonts/harfbuzz/COPYING
        JUCE/modules/juce_graphics/image_formats/jpglib/README
        JUCE/modules/juce_graphics/image_formats/libwebp/COPYING
        JUCE/modules/juce_graphics/image_formats/libwebp/PATENTS
        JUCE/modules/juce_graphics/image_formats/pnglib/LICENSE
        JUCE/modules/juce_graphics/unicode/sheenbidi/LICENSE
        Resources/Fonts/Baumans/OFL.txt
        Resources/Fonts/M_PLUS_1/OFL.txt
        Resources/Fonts/Noto_Sans_SC/OFL.txt
        Resources/Fonts/Major_Mono_Display/OFL.txt
        Resources/Fonts/Syncopate/LICENSE.txt)
    if(NOT notice_DEPENDENCIES_ONLY)
        list(PREPEND texts LICENSE.txt JUCE/LICENSE.md Resources/Licenses/AGPL-3.0.txt)
    endif()
    list(FIND formats VST3 vst3)
    list(FIND formats AU au)
    list(FIND formats AUv3 auv3)
    list(FIND formats AAX aax)
    if(vst3 GREATER_EQUAL 0)
        list(APPEND texts JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt)
    endif()
    if(au GREATER_EQUAL 0 OR auv3 GREATER_EQUAL 0)
        list(APPEND texts JUCE/modules/juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt)
    endif()
    if(aax GREATER_EQUAL 0)
        file(APPEND "${notices}" "\nThe bundled Avid AAX SDK code is used under its GPLv3 option.\n")
        list(APPEND texts JUCE/modules/juce_audio_plugin_client/AAX/SDK/LICENSE.txt)
    endif()
    foreach(path IN LISTS texts)
        file(READ "${root}/${path}" contents)
        file(APPEND "${notices}" "\n------------------------------------------------------------\n${path}\n\n${contents}\n")
    endforeach()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT OUTPUT_DIR)
        message(FATAL_ERROR "Pass -DOUTPUT_DIR=<directory> before -P.")
    endif()
    loudness_write_notices("${OUTPUT_DIR}" "${FORMATS}")
endif()
