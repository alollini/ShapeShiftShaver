# PortCheck (lab program, Mac OS 9, PowerPC), built as tools/lab/stretchcheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> PortCheck.bin; then tools/lab/mb2extfs.py PortCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(PortCheck C)
add_application(PortCheck portcheck.c CREATOR "SSpc")
target_compile_options(PortCheck PRIVATE -O2 -Wno-multichar -Wall)
