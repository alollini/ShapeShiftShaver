// Test build of the shared folder layer (tools/extfs_ad): host types only
#ifndef SYSDEPS_H
#define SYSDEPS_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef _WIN32		// (win_files.cpp)
#include <winsock2.h>
#include <windows.h>
#include <tchar.h>
#define lengthof(a) (sizeof(a) / sizeof((a)[0]))
#else
#include <dirent.h>
#include <arpa/inet.h>
#endif
typedef uint8_t uint8;   typedef int8_t int8;
typedef uint16_t uint16; typedef int16_t int16;
typedef uint32_t uint32; typedef int32_t int32;
typedef uint64_t uint64; typedef int64_t int64;
typedef uintptr_t uintptr;
#if !defined(__GLIBC__)
typedef off_t loff_t;   // glibc has it; macOS does not
#endif
#endif
