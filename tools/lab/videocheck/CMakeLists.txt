# VideoCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> VideoCheck.bin; then tools/lab/mb2extfs.py VideoCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(VideoCheck C)
add_application(VideoCheck videocheck.c CREATOR "SSvc")
target_compile_options(VideoCheck PRIVATE -O2 -Wno-multichar -Wall)
