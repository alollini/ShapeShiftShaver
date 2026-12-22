#pragma once
#include <stdint.h>
struct mach_header; extern "C" { int _NSGetExecutablePath(char *, uint32_t *); const struct mach_header *_dyld_get_image_header(uint32_t); intptr_t _dyld_get_image_vmaddr_slide(uint32_t); }
