# The generator must run on the build machine, including when building for iPadOS.
if(CMAKE_CROSSCOMPILING)
    include(ExternalProject)
    set(_font_tool_build "${CMAKE_CURRENT_BINARY_DIR}/FontSubsetHost")
    set(_font_tool "${_font_tool_build}/bin/LoudnessFontSubset")
    if(CMAKE_HOST_WIN32)
        string(APPEND _font_tool ".exe")
    endif()
    set(_font_tool_cmake_args "-DCMAKE_BUILD_TYPE=Release")
    if(CMAKE_HOST_APPLE)
        # Xcode's iOS build phases export SDKROOT to their subprocesses.
        list(APPEND _font_tool_cmake_args "-DCMAKE_OSX_SYSROOT=macosx")
    endif()
    ExternalProject_Add(LoudnessFontSubsetHost
        SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}"
        BINARY_DIR "${_font_tool_build}"
        CMAKE_ARGS ${_font_tool_cmake_args}
        BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release
        BUILD_BYPRODUCTS "${_font_tool}"
        BUILD_ALWAYS TRUE
        INSTALL_COMMAND "")
    set(_font_tool_target LoudnessFontSubsetHost)
else()
    add_subdirectory(cmake/FontSubset)
    set(_font_tool "$<TARGET_FILE:LoudnessFontSubset>")
    set(_font_tool_target LoudnessFontSubset)
endif()

set(_font_changelogs OFF)
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(_font_changelogs ON)
endif()
list(JOIN _language_files "\n" _font_languages)
set(_font_manifest "${CMAKE_CURRENT_BINARY_DIR}/font-subset-inputs.txt")
file(CONFIGURE OUTPUT "${_font_manifest}"
    CONTENT "${PROJECT_VERSION}\n${_manufacturer_email}\n${_font_changelogs}\n${_font_languages}\n"
    NEWLINE_STYLE LF)

add_custom_command(OUTPUT ${_font_subsets}
    COMMAND "${_font_tool}" "${_font_dir}" "${_font_subset_dir}" "${_font_manifest}"
    DEPENDS ${_font_tool_target} "${_font_tool}" "${_font_definitions}" "${_font_manifest}"
            ${_font_sources} ${_language_files}
    VERBATIM)
