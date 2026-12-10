function(loudness_write_notices output_dir formats)
    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    file(MAKE_DIRECTORY "${output_dir}")
    set(notices "${output_dir}/LoudnessControl-Notices.txt")
    string(ASCII 239 187 191 bom)
    file(WRITE "${notices}" "${bom}Loudness Control distribution notices\n\nCopyright and warranty terms are included in the following texts.\n")
    file(APPEND "${notices}" "\nThe Material Symbols Outlined Upgrade icon is copyright Google LLC and licensed under Apache License 2.0, reproduced below in the SheenBidi license entry.\nhttps://github.com/google/material-design-icons\n")
    set(texts
        LICENSE.txt
        JUCE/LICENSE.md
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
        list(APPEND texts JUCE/modules/juce_audio_plugin_client/AAX/SDK/LICENSE.txt)
    endif()
    foreach(path IN LISTS texts)
        file(READ "${root}/${path}" contents)
        file(APPEND "${notices}" "\n------------------------------------------------------------\n${path}\n\n${contents}\n")
    endforeach()
    if(EXISTS "${root}/packaging/Additional-Notices.txt")
        file(READ "${root}/packaging/Additional-Notices.txt" contents)
        file(APPEND "${notices}" "\n------------------------------------------------------------\n${contents}\n")
    endif()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT OUTPUT_DIR)
        message(FATAL_ERROR "Pass -DOUTPUT_DIR=<directory> before -P.")
    endif()
    loudness_write_notices("${OUTPUT_DIR}" "${FORMATS}")
endif()
