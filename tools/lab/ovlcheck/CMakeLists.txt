# OvlCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> OvlCheck.bin; then tools/lab/mb2extfs.py OvlCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(OvlCheck C)
add_application(OvlCheck ovlcheck.c CREATOR "SSov")
target_compile_options(OvlCheck PRIVATE -O2 -Wno-multichar -Wall)
