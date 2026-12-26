# AlertCheck (lab program, Mac OS 9, PowerPC), built as stretchcheck/:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> AlertCheck.bin; then tools/lab/mb2extfs.py AlertCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(AlertCheck C)
add_application(AlertCheck alertcheck.c CREATOR "SAlc")
target_compile_options(AlertCheck PRIVATE -O2 -Wno-multichar -Wall)
