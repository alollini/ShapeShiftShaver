# WildCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> WildCheck.bin; then tools/lab/mb2extfs.py WildCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(WildCheck C)
add_application(WildCheck wildcheck.c CREATOR "SSwd")
target_compile_options(WildCheck PRIVATE -O2 -Wno-multichar -Wall -Wno-pointer-sign -Wa,-maltivec)
