# cmake -S toolchains/switch_probe -B out/build/switch-probe -G Ninja -DCMAKE_TOOLCHAIN_FILE=toolchains/switch.cmake
# (needs DEVKITPRO=C:/devkitPro in the environment)
cmake_minimum_required(VERSION 3.20)
project(MarathonRecompProbe C)

add_executable(probe main.c)
target_link_libraries(probe PRIVATE nx)
nx_generate_nacp(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/probe.nacp" NAME "MarathonRecomp probe" AUTHOR "sonicnext-dev" VERSION "1.0")
nx_create_nro(probe NACP "${CMAKE_CURRENT_BINARY_DIR}/probe.nacp")
