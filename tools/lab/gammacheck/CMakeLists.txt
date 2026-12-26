# GammaCheck (lab program, Mac OS 9, PowerPC), built as stretchcheck/:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> GammaCheck.bin; then tools/lab/mb2extfs.py GammaCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(GammaCheck C)
add_application(GammaCheck gammacheck.c CREATOR "SGmc")
target_compile_options(GammaCheck PRIVATE -O2 -Wno-multichar -Wall -fno-strict-aliasing)
target_link_libraries(GammaCheck m)
