# ExpoCheck (lab program, Mac OS 9, PowerPC), built as tools/ravecheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> ExpoCheck.bin; then tools/lab/mb2extfs.py ExpoCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(ExpoCheck C)
add_application(ExpoCheck expocheck.c CREATOR "SSex")
target_compile_options(ExpoCheck PRIVATE -O2 -Wno-multichar -Wall)
