# PowerCheck (lab program, Mac OS 9, PowerPC), built as tools/lab/stretchcheck:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68-build>/toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   make        -> PowerCheck.bin; then tools/lab/mb2extfs.py PowerCheck.bin <UNIX folder>
cmake_minimum_required(VERSION 3.10)
project(PowerCheck C)
add_application(PowerCheck powercheck.c CREATOR "SSpw")
target_compile_options(PowerCheck PRIVATE -O2 -Wno-multichar -Wall)
target_link_libraries(PowerCheck PowerMgrLib InterfaceLib)
