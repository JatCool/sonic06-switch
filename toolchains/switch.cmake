# devkitPro's Switch.cmake for native Windows CMake + Ninja. devkitPro insists on msys2 CMake, but then
# msys paths (/d/...) end up in files the native gcc reads (PCH headers, depfiles) and the build breaks.
# This is Switch.cmake minus that check, with Windows paths throughout.
cmake_minimum_required(VERSION 3.20)

if (DEFINED ENV{DEVKITPRO} AND NOT "$ENV{DEVKITPRO}" MATCHES "^/")
    file(TO_CMAKE_PATH "$ENV{DEVKITPRO}" DEVKITPRO)
else()
    set(DEVKITPRO "C:/devkitPro")
endif()

set(CMAKE_SYSTEM_NAME NintendoSwitch)
list(APPEND CMAKE_MODULE_PATH "${DEVKITPRO}/cmake")

include(dkp-toolchain-common)
# The macro would point this at the including file's directory, i.e. ours.
set(CMAKE_USER_MAKE_RULES_OVERRIDE "${DEVKITPRO}/cmake/dkp-rule-overrides.cmake")
set(DKP_BIN2S_ALIGNMENT 8)
__dkp_toolchain(devkitA64 aarch64 aarch64-none-elf)
# It splits PATH on ':' (msys style), which shreds Windows paths; Windows PATH is already a CMake list.
file(TO_CMAKE_PATH "$ENV{PATH}" CMAKE_SYSTEM_PROGRAM_PATH)

set(NX_ROOT "${DEVKITPRO}/libnx")
set(DKP_INSTALL_PREFIX_INIT "${DEVKITPRO}/portlibs/switch")
__dkp_platform_prefix("${DEVKITPRO}/portlibs/switch" "${NX_ROOT}")

# aarch64-none-elf-pkg-config is a bash script; native CMake can't run it, so no pkg-config here.
foreach (NX_TOOL elf2nro elf2kip elf2nso build_pfs0 nacptool npdmtool uam)
    string(TOUPPER "NX_${NX_TOOL}_EXE" NX_TOOL_VAR)
    find_program(${NX_TOOL_VAR} NAMES ${NX_TOOL} HINTS "${DEVKITPRO}/tools/bin")
endforeach()

find_file(NX_DEFAULT_ICON NAMES default_icon.jpg HINTS "${NX_ROOT}" NO_CMAKE_FIND_ROOT_PATH)
