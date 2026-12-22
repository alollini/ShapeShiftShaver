#pragma once
#include <sys/types.h>
#include <time.h>
struct attrlist { unsigned short bitmapcount; u_int16_t reserved; u_int32_t commonattr, volattr, dirattr, fileattr, forkattr; };
#define ATTR_BIT_MAP_COUNT 5
#define ATTR_CMN_CRTIME 0x200
#define ATTR_CMN_MODTIME 0x400
#define ATTR_CMN_FNDRINFO 0x4000
#define FSOPT_NOFOLLOW 1
extern "C" { int getattrlist(const char *, void *, void *, size_t, unsigned); int setattrlist(const char *, void *, void *, size_t, unsigned); }
