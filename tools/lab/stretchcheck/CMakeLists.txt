# StretchCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> StretchCheck.bin; then tools/lab/mb2extfs.py StretchCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(StretchCheck C)
add_application(StretchCheck stretchcheck.c CREATOR "SSsc")
target_compile_options(StretchCheck PRIVATE -O2 -Wno-multichar -Wall)
