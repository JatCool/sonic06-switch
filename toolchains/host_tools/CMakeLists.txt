# Native build of the code generators for the Switch cross build (see MARATHON_RECOMP_HOST_TOOLS_DIR).
# cmake -S toolchains/host_tools -B out/build/host-tools -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake_minimum_required(VERSION 3.20)
project(MarathonRecompHostTools C CXX)

# Same CRT as the main build; XenonRecomp's subproject forces it, so all tools must match.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(MARATHON_RECOMP_TOOLS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../tools")
add_subdirectory("${MARATHON_RECOMP_TOOLS_ROOT}" tools)

# Set by MarathonRecompLib in the normal build; the imported tool can't get it there.
target_compile_definitions(XenosRecomp PRIVATE MARATHON_RECOMP)

# DKSH cache helper (extract SPIR-V from the XenosRecomp cache / pack DKSH files); see toolchains/gen_dksh_cache.ps1.
set(SMOLV_SOURCE_DIR "${MARATHON_RECOMP_TOOLS_ROOT}/XenosRecomp/thirdparty/smol-v/source")
add_executable(dksh_pack dksh_pack.cpp "${SMOLV_SOURCE_DIR}/smolv.cpp")
target_include_directories(dksh_pack PRIVATE "${SMOLV_SOURCE_DIR}")
target_link_libraries(dksh_pack PRIVATE libzstd_static)
set_target_properties(dksh_pack PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
