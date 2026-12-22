#pragma once
#include <stddef.h>
extern "C" { int sysctlbyname(const char *, void *, size_t *, void *, size_t); int sysctl(int *, unsigned, void *, size_t *, void *, size_t); }
#define CTL_KERN 1
#define CTL_HW 6
