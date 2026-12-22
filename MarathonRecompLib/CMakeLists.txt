project("MarathonRecompLib")

add_compile_options(
    -fno-strict-aliasing
)

if (WIN32)
    add_compile_options(/fp:strict)
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC (devkitA64) has no -ffp-model; these are the parts of "strict" the guest FPU emulation relies on.
    add_compile_options(-ffp-contract=off -frounding-math)
else()
    add_compile_options(-ffp-model=strict)
endif()

set(GENERATED_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

set(XENON_RECOMP_IN_SWITCH_TABLE "${CMAKE_CURRENT_SOURCE_DIR}/config/switch_table.toml")
set(XENON_RECOMP_IN_XEX "${CMAKE_CURRENT_SOURCE_DIR}/private/default.xex")
set(XENON_RECOMP_OUT_DIR "${GENERATED_OUT_DIR}/ppc")
file(MAKE_DIRECTORY "${XENON_RECOMP_OUT_DIR}")

set(XENON_RECOMP_IN_CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/config/Marathon.toml.in")
set(XENON_RECOMP_OUT_CONFIG_DIR "${CMAKE_CURRENT_BINARY_DIR}")
set(XENON_RECOMP_OUT_CONFIG "${XENON_RECOMP_OUT_CONFIG_DIR}/Marathon.toml")

# XenonRecomp wants paths relative to the config file directory.
file(RELATIVE_PATH XENON_RECOMP_IN_SWITCH_TABLE_REL "${XENON_RECOMP_OUT_CONFIG_DIR}" "${XENON_RECOMP_IN_SWITCH_TABLE}")
file(RELATIVE_PATH XENON_RECOMP_IN_XEX_REL "${XENON_RECOMP_OUT_CONFIG_DIR}" "${XENON_RECOMP_IN_XEX}")
file(RELATIVE_PATH XENON_RECOMP_OUT_DIR_REL "${XENON_RECOMP_OUT_CONFIG_DIR}" "${XENON_RECOMP_OUT_DIR}")

# Registers as C++ locals instead of context memory: needed for the Switch CPU, not tested on the other platforms.
if (NINTENDO_SWITCH)
    set(XENON_RECOMP_OPTIMIZE true)
else()
    set(XENON_RECOMP_OPTIMIZE false)
endif()

configure_file("${XENON_RECOMP_IN_CONFIG}" "${XENON_RECOMP_OUT_CONFIG}")

set(XENON_RECOMP_IN_PPC_CONTEXT "${MARATHON_RECOMP_TOOLS_ROOT}/XenonRecomp/XenonUtils/ppc_context.h")

set(MARATHON_RECOMP_PPC_RECOMPILED_SOURCES
    "${XENON_RECOMP_OUT_DIR}/ppc_config.h"
    "${XENON_RECOMP_OUT_DIR}/ppc_context.h"
    "${XENON_RECOMP_OUT_DIR}/ppc_func_mapping.cpp"
    "${XENON_RECOMP_OUT_DIR}/ppc_recomp_shared.h"
)

foreach(i RANGE 0 145)
    list(APPEND MARATHON_RECOMP_PPC_RECOMPILED_SOURCES "${XENON_RECOMP_OUT_DIR}/ppc_recomp.${i}.cpp")
endforeach()

add_custom_command(
    OUTPUT 
        ${MARATHON_RECOMP_PPC_RECOMPILED_SOURCES}
    COMMAND 
        $<TARGET_FILE:XenonRecomp> "${XENON_RECOMP_OUT_CONFIG}" "${XENON_RECOMP_IN_PPC_CONTEXT}"
    DEPENDS
        XenonRecomp
        "${XENON_RECOMP_OUT_CONFIG}"
        "${XENON_RECOMP_IN_PPC_CONTEXT}"
        "${XENON_RECOMP_IN_SWITCH_TABLE}"
        "${XENON_RECOMP_IN_XEX}"
    USES_TERMINAL
)

set(XENOS_RECOMP_IN_DIR "${CMAKE_CURRENT_BINARY_DIR}/shader")
set(XENOS_RECOMP_XEX_IN_DIR "${XENOS_RECOMP_IN_DIR}/xex")
set(XENOS_RECOMP_OUT_DIR "${GENERATED_OUT_DIR}/shader")
set(XENOS_RECOMP_OUT_FILE "${XENOS_RECOMP_OUT_DIR}/shader_cache.cpp")
file(MAKE_DIRECTORY "${XENOS_RECOMP_IN_DIR}")
file(MAKE_DIRECTORY "${XENOS_RECOMP_OUT_DIR}")

add_custom_command(
    OUTPUT
        "${XENOS_RECOMP_IN_DIR}"
    COMMAND
        $<TARGET_FILE:u8extract> "${CMAKE_CURRENT_SOURCE_DIR}/private/shader.arc" "${XENOS_RECOMP_IN_DIR}"
    COMMAND
        $<TARGET_FILE:u8extract> "${CMAKE_CURRENT_SOURCE_DIR}/private/shader_lt.arc" "${XENOS_RECOMP_IN_DIR}"
    COMMAND
        $<TARGET_FILE:xexshaderextract> "${XENON_RECOMP_IN_XEX}" "${XENOS_RECOMP_XEX_IN_DIR}"
    DEPENDS
        u8extract
        "${CMAKE_CURRENT_SOURCE_DIR}/private/shader.arc"
        "${CMAKE_CURRENT_SOURCE_DIR}/private/shader_lt.arc"
        xexshaderextract
        "${XENON_RECOMP_IN_XEX}"
)

set(XENOS_RECOMP_ROOT "${MARATHON_RECOMP_TOOLS_ROOT}/XenosRecomp/XenosRecomp")
set(XENOS_RECOMP_INCLUDE "${XENOS_RECOMP_ROOT}/shader_common.h")

if (NOT NINTENDO_SWITCH) # Switch imports a prebuilt XenosRecomp (toolchains/host_tools sets this).
    target_compile_definitions(XenosRecomp PRIVATE MARATHON_RECOMP)
endif()

add_custom_command(
    OUTPUT 
        "${XENOS_RECOMP_OUT_FILE}"
    COMMAND
        $<TARGET_FILE:XenosRecomp> "${XENOS_RECOMP_IN_DIR}" "${XENOS_RECOMP_OUT_FILE}" "${XENOS_RECOMP_INCLUDE}"
    DEPENDS
        XenosRecomp
        "${XENOS_RECOMP_IN_DIR}"
        ${XENOS_RECOMP_INCLUDE}
    USES_TERMINAL
)

# Generated shader_cache.cpp references header next to it.
set(XENOS_RECOMP_IN_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/shader/shader_cache.h")
set(XENOS_RECOMP_OUT_HEADER "${XENOS_RECOMP_OUT_DIR}/shader_cache.h")

add_custom_command(
    OUTPUT
        "${XENOS_RECOMP_OUT_HEADER}"
    COMMAND
        ${CMAKE_COMMAND} -E copy "${XENOS_RECOMP_IN_HEADER}" "${XENOS_RECOMP_OUT_HEADER}"
    DEPENDS
        "${XENOS_RECOMP_IN_HEADER}"
)


if (NINTENDO_SWITCH)
    # deko3d shaders: the same extracted shaders recompiled as the DEKO3D "cbuffer variant" (shader_common_deko.h),
    # SPIR-V -> spirv-cross -> text post-pass -> uam (toolchains/spirv_to_dksh.ps1), packed into dksh_cache.cpp.
    set(DKSH_SPIRV_CROSS "${MARATHON_RECOMP_THIRDPARTY_ROOT}/vcpkg/installed/x64-windows-static/tools/spirv-cross/spirv-cross.exe" CACHE FILEPATH "spirv-cross used by the DKSH shader build.")
    set(DKSH_UAM "${DEVKITPRO}/tools/bin/uam.exe" CACHE FILEPATH "uam (deko3d shader compiler) used by the DKSH shader build.")
    find_program(HOST_TOOL_dksh_pack NAMES dksh_pack PATHS "${MARATHON_RECOMP_HOST_TOOLS_DIR}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    find_program(DKSH_POWERSHELL NAMES powershell pwsh NO_CMAKE_FIND_ROOT_PATH REQUIRED)

    set(DKSH_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}/dksh")
    set(DKSH_OUT_FILE "${XENOS_RECOMP_OUT_DIR}/dksh_cache.cpp")
    set(DKSH_OUT_HEADER "${XENOS_RECOMP_OUT_DIR}/dksh_cache.h")
    set(DKSH_SCRIPT "${CMAKE_SOURCE_DIR}/toolchains/spirv_to_dksh.ps1")

    add_custom_command(
        OUTPUT
            "${DKSH_OUT_FILE}"
        COMMAND ${CMAKE_COMMAND} -E remove_directory "${DKSH_WORK_DIR}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${DKSH_WORK_DIR}/spv" "${DKSH_WORK_DIR}/dksh"
        COMMAND $<TARGET_FILE:XenosRecomp> "${XENOS_RECOMP_IN_DIR}" "${DKSH_WORK_DIR}/shader_cache_deko.cpp" "${CMAKE_SOURCE_DIR}/toolchains/shader_common_deko.h"
        COMMAND "${HOST_TOOL_dksh_pack}" extract "${DKSH_WORK_DIR}/shader_cache_deko.cpp" "${DKSH_WORK_DIR}/spv"
        COMMAND "${DKSH_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass -File "${DKSH_SCRIPT}"
            -InDir "${DKSH_WORK_DIR}/spv" -OutDir "${DKSH_WORK_DIR}/dksh" -SpirvCross "${DKSH_SPIRV_CROSS}" -Uam "${DKSH_UAM}"
        COMMAND "${HOST_TOOL_dksh_pack}" pack "${DKSH_WORK_DIR}/dksh" "${DKSH_OUT_FILE}"
        DEPENDS
            XenosRecomp
            "${XENOS_RECOMP_IN_DIR}"
            "${CMAKE_SOURCE_DIR}/toolchains/shader_common_deko.h"
            "${XENOS_RECOMP_INCLUDE}"
            "${DKSH_SCRIPT}"
            "${DKSH_OUT_HEADER}"
        USES_TERMINAL
    )

    add_custom_command(
        OUTPUT
            "${DKSH_OUT_HEADER}"
        COMMAND
            ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/shader/dksh_cache.h" "${DKSH_OUT_HEADER}"
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/shader/dksh_cache.h"
    )
endif()

add_library(MarathonRecompLib
    ${MARATHON_RECOMP_PPC_RECOMPILED_SOURCES}
    "${XENOS_RECOMP_OUT_HEADER}"
    "${XENOS_RECOMP_OUT_FILE}"
)

target_include_directories(MarathonRecompLib PUBLIC ${GENERATED_OUT_DIR})
target_include_directories(MarathonRecompLib PRIVATE "${MARATHON_RECOMP_TOOLS_ROOT}/XenonRecomp/thirdparty/simde")
target_precompile_headers(MarathonRecompLib PUBLIC "${XENON_RECOMP_OUT_DIR}/ppc_recomp_shared.h")

if (NINTENDO_SWITCH)
    target_sources(MarathonRecompLib PRIVATE "${DKSH_OUT_HEADER}" "${DKSH_OUT_FILE}")
    if (MARATHON_SWITCH_PGO STREQUAL "generate")
        # No value profiles: libgcov keeps those in thread-local storage the way Linux does.
        target_compile_options(MarathonRecompLib PRIVATE -fprofile-generate -fno-profile-values)
    elseif (MARATHON_SWITCH_PGO STREQUAL "use")
        # GCC looks for the counts (.gcda) next to the object file. Functions that changed since are built without them.
        set(PGO_FILE "${CMAKE_SOURCE_DIR}/switch/pgo.tar.xz")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PGO_FILE}")
        set(PGO_DIR "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/MarathonRecompLib.dir/generated/ppc")
        file(ARCHIVE_EXTRACT INPUT "${PGO_FILE}" DESTINATION "${PGO_DIR}")
        set_source_files_properties(${MARATHON_RECOMP_PPC_RECOMPILED_SOURCES} PROPERTIES OBJECT_DEPENDS "${PGO_FILE}")
        # partial-training: code that did not run is not made smaller and slower, it may be a level nobody recorded.
        # Unrolling and the like made the code 5-15% larger, which this CPU does not need.
        target_compile_options(MarathonRecompLib PRIVATE -fprofile-use -fprofile-partial-training -fprofile-correction
            -fno-unroll-loops -fno-peel-loops -fno-tracer -Wno-missing-profile -Wno-error=coverage-mismatch)
    endif()
endif()
