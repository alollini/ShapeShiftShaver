# Circle (lab program, Mac OS 9, PowerPC), built as stretchcheck/:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> Circle.bin; then tools/lab/mb2extfs.py Circle.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(Circle C)
add_application(Circle circle.c CREATOR "SCir")
target_compile_options(Circle PRIVATE -O2 -Wno-multichar -Wall)
