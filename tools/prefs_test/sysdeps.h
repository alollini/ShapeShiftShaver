// Just enough of sysdeps.h for prefs.cpp on its own (tools/prefs_test)
#ifndef SYSDEPS_H
#define SYSDEPS_H
#include <stdint.h>
#include <sys/types.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
typedef off_t loff_t;				// sys.h uses it (glibc has its own)
#endif
typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef uint32_t uintptr32;
#endif
