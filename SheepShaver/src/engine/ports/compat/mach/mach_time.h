/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mach_absolute_time for the systems that are not macOS: its ticks are nanoseconds. */
#pragma once
#include "../pp_compat.h"
typedef struct {
    uint32_t numer, denom;
} mach_timebase_info_data_t;
static inline int mach_timebase_info(mach_timebase_info_data_t *t) {
    t->numer = t->denom = 1;
    return 0;
}
static inline uint64_t mach_absolute_time(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
