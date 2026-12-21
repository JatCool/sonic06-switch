cmake_policy(SET CMP0077 NEW)

set(MSDF_ATLAS_BUILD_STANDALONE OFF)
set(MSDF_ATLAS_USE_SKIA OFF)
set(MSDF_ATLAS_NO_ARTERY_FONT ON)
set(MSDFGEN_DISABLE_PNG ON)

set(SDLMIXER_DEPS_SHARED OFF)
set(SDLMIXER_VENDORED ON)
set(SDLMIXER_FLAC OFF)
set(SDLMIXER_MOD OFF)
set(SDLMIXER_MP3 OFF)
set(SDLMIXER_MIDI OFF)
set(SDLMIXER_OPUS OFF)
set(SDLMIXER_VORBIS_STB OFF)
set(SDLMIXER_WAVPACK OFF)

if (CMAKE_SYSTEM_NAME MATCHES "Linux")
    set(PLUME_SDL3_VULKAN_ENABLED ON CACHE BOOL "")
endif()

if (WIN32)
    set(PLUME_D3D12_AGILITY_SDK_ENABLED ON CACHE BOOL "")
endif()

if (APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(BASE_ARCHITECTURE "${CMAKE_OSX_ARCHITECTURES}")
elseif (CMAKE_SYSTEM_PROCESSOR)
    set(BASE_ARCHITECTURE "${CMAKE_SYSTEM_PROCESSOR}")
else()
    set(BASE_ARCHITECTURE "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

# Next, match common architecture strings down to a known common value.
if (BASE_ARCHITECTURE MATCHES "(x86)|(X86)|(amd64)|(AMD64)")
    set(ARCHITECTURE "x86_64")
elseif (BASE_ARCHITECTURE MATCHES "(aarch64)|(AARCH64)|(arm64)|(ARM64)")
    set(ARCHITECTURE "arm64")
else()
    message(FATAL_ERROR "Unsupported CPU architecture: ${BASE_ARCHITECTURE}")
endif()

if (NINTENDO_SWITCH)
    # switch-freetype's config hardcodes msys paths (/opt/devkitpro/...) for its deps; relink by name.
    find_package(freetype CONFIG REQUIRED)
    set_target_properties(freetype PROPERTIES INTERFACE_LINK_LIBRARIES "harfbuzz;png;bz2;z")
endif()
add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/msdf-atlas-gen")
if (NOT NINTENDO_SWITCH)
    add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/nativefiledialog-extended")
endif()
add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/o1heap")
if (NINTENDO_SWITCH)
    # SDL3 has no Switch port: portable core + dummy drivers (thirdparty/sdl_switch).
    add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/sdl_switch")
else()
    add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/SDL")
endif()
add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/SDL_mixer")
# TODO(switch phase 4): plume needs a deko3d backend; until then Switch uses its headers only.
if (NOT NINTENDO_SWITCH)
    add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/plume")
endif()
if (NINTENDO_SWITCH)
    # No ffmpeg-core prebuilt for Switch, and devkitPro's switch-ffmpeg lacks its xmaframes decoder, so
    # ffmpeg 7.1 + ffmpeg-core's xmaframes patch is built separately (toolchains/build_switch_ffmpeg.sh).
    set(MARATHON_RECOMP_SWITCH_FFMPEG_DIR "${CMAKE_SOURCE_DIR}/out/ffmpeg-switch" CACHE PATH "Static Switch ffmpeg with the xmaframes decoder.")
    set(FF "${MARATHON_RECOMP_SWITCH_FFMPEG_DIR}")
    if (NOT EXISTS "${FF}/include/libavcodec/codec_id.h")
        message(FATAL_ERROR "No Switch ffmpeg at ${FF}; build it with toolchains/build_switch_ffmpeg.sh.")
    endif()
    add_library(ffmpeg INTERFACE)
    target_include_directories(ffmpeg INTERFACE "${FF}/include")
    # Full paths so the portlib copies in the default search path can't be picked instead.
    target_link_libraries(ffmpeg INTERFACE
        "${FF}/lib/libavformat.a" "${FF}/lib/libavcodec.a" "${FF}/lib/libswscale.a"
        "${FF}/lib/libswresample.a" "${FF}/lib/libavutil.a" m nx)
else()
    add_subdirectory("${MARATHON_RECOMP_THIRDPARTY_ROOT}/ffmpeg-core")
endif()
