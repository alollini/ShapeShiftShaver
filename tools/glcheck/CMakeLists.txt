# GLCheck (Mac OS 9, PowerPC), Retro68 toolchain: see ../ravecheck/CMakeLists.txt
cmake_minimum_required(VERSION 3.10)
project(GLCheck C)
add_application(GLCheck glcheck.c CREATOR "SSgc")
target_compile_options(GLCheck PRIVATE -O2 -ffunction-sections -Wno-multichar -Wall)
set_target_properties(GLCheck PROPERTIES LINK_FLAGS "-Wl,-gc-sections")
target_link_libraries(GLCheck m)
