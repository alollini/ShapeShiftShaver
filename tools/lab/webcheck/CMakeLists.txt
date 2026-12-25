# WebCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> WebCheck.bin; then tools/lab/mb2extfs.py WebCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(WebCheck C)
add_application(WebCheck webcheck.c CREATOR "SSwb")
target_compile_options(WebCheck PRIVATE -O2 -Wno-multichar -Wall)
