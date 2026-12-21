# SDL3 for Nintendo Switch: SDL's own CMake has no Switch platform, so build the portable core
# plus pthread/unix/dummy backends with our SDL_build_config.h. Exposes the same targets as SDL.
set(SDL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../SDL")
set(S "${SDL_DIR}/src")

file(GLOB SDL_SWITCH_SOURCES
    "${S}/*.c"
    "${S}/atomic/*.c"
    "${S}/audio/*.c" "${S}/audio/dummy/*.c"
    "${S}/camera/*.c" "${S}/camera/dummy/*.c"
    "${S}/core/SDL_core_unsupported.c"
    "${S}/cpuinfo/*.c"
    "${S}/dialog/*.c" "${S}/dialog/dummy/*.c"
    "${S}/dynapi/*.c"
    "${S}/events/*.c"
    "${S}/filesystem/*.c" "${S}/filesystem/dummy/*.c" "${S}/filesystem/posix/*.c"
    "${S}/haptic/*.c" "${S}/haptic/dummy/*.c"
    "${S}/io/*.c" "${S}/io/generic/*.c"
    "${S}/joystick/*.c" "${S}/joystick/dummy/*.c" "${S}/joystick/virtual/*.c"
    "${S}/libm/*.c"
    "${S}/loadso/dummy/*.c"
    "${S}/locale/*.c" "${S}/locale/dummy/*.c"
    "${S}/main/*.c" "${S}/main/generic/*.c"
    "${S}/misc/*.c" "${S}/misc/dummy/*.c"
    "${S}/power/*.c"
    "${S}/process/*.c" "${S}/process/dummy/*.c"
    "${S}/sensor/*.c" "${S}/sensor/dummy/*.c"
    "${S}/stdlib/*.c"
    "${S}/storage/*.c" "${S}/storage/generic/*.c"
    "${S}/thread/*.c" "${S}/thread/pthread/*.c"
    "${S}/time/*.c" "${S}/time/unix/*.c"
    "${S}/timer/*.c" "${S}/timer/unix/*.c"
    "${S}/tray/*.c" "${S}/tray/dummy/*.c"
    "${S}/video/*.c" "${S}/video/dummy/*.c" "${S}/video/yuv2rgb/*.c"
    "${S}/render/*.c"
    "${S}/gpu/*.c"
)

list(APPEND SDL_SWITCH_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/SDL_sysjoystick_switch.c" "${CMAKE_CURRENT_SOURCE_DIR}/SDL_switchvideo.c")
add_library(SDL3-static STATIC ${SDL_SWITCH_SOURCES})
# Our config dir first so it shadows SDL's include/build_config/SDL_build_config.h.
target_include_directories(SDL3-static
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${SDL_DIR}/include/build_config" "${S}"
    PUBLIC "${SDL_DIR}/include")
# SDL_dynapi.h turns dynapi off for unknown platforms by itself.
target_compile_definitions(SDL3-static PRIVATE USING_GENERATED_CONFIG_H)
target_link_libraries(SDL3-static PUBLIC nx)

add_library(SDL3_Headers INTERFACE)
target_include_directories(SDL3_Headers INTERFACE "${SDL_DIR}/include")

add_library(SDL3::SDL3-static ALIAS SDL3-static)
add_library(SDL3::SDL3 ALIAS SDL3-static)
add_library(SDL3::Headers ALIAS SDL3_Headers)

# newlib/libnx gaps, borrowed from platforms SDL already handles: no struct tm::tm_gmtoff (like Solaris)
# and no pthread sched_* priority API (like RISC OS, where SetThreadPriority is a no-op).
set_source_files_properties("${S}/time/unix/SDL_systime.c" PROPERTIES COMPILE_DEFINITIONS "sun=1;timezone=_timezone") # newlib only exposes _timezone
set_source_files_properties("${S}/thread/pthread/SDL_systhread.c" PROPERTIES COMPILE_DEFINITIONS "SDL_PLATFORM_RISCOS=1")
