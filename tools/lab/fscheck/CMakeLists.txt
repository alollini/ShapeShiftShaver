# FSCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> FSCheck.bin; then tools/lab/mb2extfs.py FSCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(FSCheck C)
add_application(FSCheck fscheck.c CREATOR "SSfs")
target_compile_options(FSCheck PRIVATE -O2 -Wno-multichar -Wall)
