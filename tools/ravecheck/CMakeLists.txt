# RaveCheck (Mac OS 9, PowerPC), Retro68 toolchain:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> RaveCheck.bin (MacBinary), RaveCheck.dsk
cmake_minimum_required(VERSION 3.10)
project(RaveCheck C)
add_application(RaveCheck
    ravecheck.c
    ravecheck.r
    CREATOR "SSrc")
target_compile_options(RaveCheck PRIVATE -O2 -ffunction-sections -Wno-multichar -Wall)
set_target_properties(RaveCheck PROPERTIES LINK_FLAGS "-Wl,-gc-sections")
target_link_libraries(RaveCheck m)
