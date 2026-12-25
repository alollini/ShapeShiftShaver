# SprocketCheck (lab program, Mac OS 9, PowerPC), built as stretchcheck/:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> SprocketCheck.bin; then tools/lab/mb2extfs.py SprocketCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(SprocketCheck C)
add_application(SprocketCheck sprocketcheck.c CREATOR "SSpc")
target_compile_options(SprocketCheck PRIVATE -O2 -Wno-multichar -Wall)
