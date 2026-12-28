# System Folder Cleaner (68k application, Mac OS 8 and 9), Retro68 toolchain:
#   mkdir build && cd build
#   cmake .. -DCMAKE_TOOLCHAIN_FILE=<Retro68>/m68k-apple-macos/cmake/retro68.toolchain.cmake
#   make        -> SystemFolderCleaner.bin (MacBinary)
cmake_minimum_required(VERSION 3.10)
project(SystemFolderCleaner C)
add_application(SystemFolderCleaner
    cleaner.c
    cleaner.r
    CREATOR "SSfc")
target_compile_options(SystemFolderCleaner PRIVATE -Os -ffunction-sections -Wno-multichar -Wall -Wno-pointer-sign)
set_target_properties(SystemFolderCleaner PROPERTIES LINK_FLAGS "-Wl,-gc-sections")
