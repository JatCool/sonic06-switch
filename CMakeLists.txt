cmake_minimum_required (VERSION 3.20)

# The Switch build uses devkitPro portlibs instead of vcpkg.
if(NOT DEFINED ENV{VCPKG_ROOT} AND NOT CMAKE_TOOLCHAIN_FILE MATCHES "[Ss]witch\\.cmake$")
    message(FATAL_ERROR "VCPKG_ROOT is not defined!")
endif()

set(MARATHON_RECOMP_THIRDPARTY_ROOT ${CMAKE_SOURCE_DIR}/thirdparty)
set(MARATHON_RECOMP_TOOLS_ROOT ${CMAKE_SOURCE_DIR}/tools)
set(CMAKE_CXX_STANDARD 20)
set(BUILD_SHARED_LIBS OFF)

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo,Release>:ProgramDatabase>>")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project("MarathonRecomp-ALL")

if (APPLE)
    enable_language(OBJC OBJCXX)
endif()

if (CMAKE_OSX_ARCHITECTURES)
    set(MARATHON_RECOMP_ARCHITECTURE ${CMAKE_OSX_ARCHITECTURES})
elseif(CMAKE_SYSTEM_PROCESSOR)
    set(MARATHON_RECOMP_ARCHITECTURE ${CMAKE_SYSTEM_PROCESSOR})
else()
    set(MARATHON_RECOMP_ARCHITECTURE ${CMAKE_HOST_SYSTEM_PROCESSOR})
endif()
string(TOLOWER "${MARATHON_RECOMP_ARCHITECTURE}" MARATHON_RECOMP_ARCHITECTURE)
message(STATUS "Detected architecture: ${MARATHON_RECOMP_ARCHITECTURE}")

if (MARATHON_RECOMP_ARCHITECTURE STREQUAL "x86_64" OR MARATHON_RECOMP_ARCHITECTURE STREQUAL "amd64")
    # Target Sandy Bridge for all projects
    add_compile_options(
        -march=sandybridge
    )
endif()

if (NINTENDO_SWITCH)
    # Tegra X1: 3x A57 usable by applications.
    add_compile_options(-mcpu=cortex-a57 "SHELL:-include ${CMAKE_SOURCE_DIR}/toolchains/switch_gcc_compat.h")
    # vmsum3fp/vmsum4fp (dot products, 10-17% of the Havok step) summed in f64 instead of emulated bit for bit:
    # 13-16 instructions instead of ~80, within 1 ulp of the guest unless terms cancel. OFF restores the exact one.
    option(MARATHON_SWITCH_FAST_VMSUM "Switch: fast, not bit exact VMX dot products" ON)
    if (MARATHON_SWITCH_FAST_VMSUM)
        add_compile_definitions(PPC_VMX_FAST_DOT)
    endif()
    # "use": the compiler optimizes the game's code by switch/pgo.tar.xz, the counts of a played game.
    # "generate": a slow build that counts every branch of the game's code and saves pgo.bin on ZL+ZR+L+R (docs/SWITCH_HANDOFF.md).
    set(MARATHON_SWITCH_PGO "use" CACHE STRING "Switch: profile of the game's code for the compiler: off, generate, use")
    # GCC-only error clang doesn't have: members named like their type (e.g. `Foo Foo;`) in game headers.
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-changes-meaning>)
    # POSIX headers newlib lacks (sys/mman.h).
    include_directories(SYSTEM "${CMAKE_SOURCE_DIR}/toolchains/switch_include")
endif()

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    # Normally only defined by Visual Studio, added for consistency
    add_compile_definitions(_DEBUG)
endif()

if (NOT WIN32)
    # Release has no debug info by default
    add_compile_options("$<$<CONFIG:Release>:-g>")
endif()

add_subdirectory(${MARATHON_RECOMP_THIRDPARTY_ROOT})

if (NINTENDO_SWITCH)
    # Build tools run on the host, so they are built in a separate native configure and imported here.
    # TODO(switch phase 0): XenonUtils (linked by MarathonRecomp) still needs a cross-compiled target.
    set(MARATHON_RECOMP_HOST_TOOLS_DIR "" CACHE PATH "Directory with natively built file_to_c, XenonRecomp, XenosRecomp, u8extract and xexshaderextract.")

    foreach (HOST_TOOL file_to_c XenonRecomp XenosRecomp u8extract xexshaderextract)
        find_program(HOST_TOOL_${HOST_TOOL} NAMES ${HOST_TOOL} PATHS "${MARATHON_RECOMP_HOST_TOOLS_DIR}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH REQUIRED)
        add_executable(${HOST_TOOL} IMPORTED GLOBAL)
        set_target_properties(${HOST_TOOL} PROPERTIES IMPORTED_LOCATION "${HOST_TOOL_${HOST_TOOL}}")
    endforeach()

    # Libraries the game links that normally come in with the tools, cross-compiled here.
    set(THIRDPARTY_ROOT "${MARATHON_RECOMP_TOOLS_ROOT}/XenonRecomp/thirdparty")
    add_subdirectory("${THIRDPARTY_ROOT}" xenon_thirdparty)
    add_subdirectory("${MARATHON_RECOMP_TOOLS_ROOT}/XenonRecomp/XenonUtils" XenonUtils)
    set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "")
    set(ZSTD_BUILD_SHARED OFF CACHE BOOL "")
    set(ZSTD_BUILD_TESTS OFF CACHE BOOL "")
    add_subdirectory("${MARATHON_RECOMP_TOOLS_ROOT}/XenosRecomp/thirdparty/zstd/build/cmake" zstd)
else()
    add_subdirectory(${MARATHON_RECOMP_TOOLS_ROOT})
endif()

# Include sub-projects.
add_subdirectory("MarathonRecompLib")
add_subdirectory("MarathonRecomp")
