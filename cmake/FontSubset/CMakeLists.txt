cmake_minimum_required(VERSION 3.22)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(LoudnessFontTools LANGUAGES CXX)
endif()

set(_harfbuzz "${CMAKE_CURRENT_SOURCE_DIR}/../../ThirdParty/HarfBuzz/src")
if(NOT EXISTS "${_harfbuzz}/harfbuzz-subset.cc")
    message(FATAL_ERROR "HarfBuzz sources are missing. Run git submodule update --init --recursive from the repository root.")
endif()
add_executable(LoudnessFontSubset Main.cpp "${_harfbuzz}/harfbuzz-subset.cc")
target_compile_features(LoudnessFontSubset PRIVATE cxx_std_17)
target_include_directories(LoudnessFontSubset PRIVATE "${_harfbuzz}")
target_compile_definitions(LoudnessFontSubset PRIVATE HB_EXPERIMENTAL_API)
if(MSVC)
    target_compile_options(LoudnessFontSubset PRIVATE /bigobj)
elseif(MINGW)
    target_link_options(LoudnessFontSubset PRIVATE -municode)
endif()

if(APPLE)
    set_target_properties(LoudnessFontSubset PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set_target_properties(LoudnessFontSubset PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/bin>")
    if(CMAKE_GENERATOR STREQUAL "Xcode")
        # This executable runs on the build Mac and never ships in the app.
        set_target_properties(LoudnessFontSubset PROPERTIES XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
    endif()
endif()
