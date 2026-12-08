/* Minimal config.h: Linux x86_64, PowerPC JIT with the INTEL-MAC precompiled ops
   (low memory and kernel data redirected as in the macOS x86_64 app, 0.1.28),
   guest address == host address (REAL_ADDRESSING). Test use only. */
#ifndef CONFIG_H
#define CONFIG_H
#define EMULATED_PPC 1
#define ENABLE_DYNGEN 1
#define HAVE_CEIL 1
#define HAVE_CEILF 1
#define HAVE_EXP2 1
#define HAVE_EXP2F 1
#define HAVE_FLOOR 1
#define HAVE_FLOORF 1
#define HAVE_LOG2 1
#define HAVE_LOG2F 1
#define HAVE_ROUND 1
#define HAVE_ROUNDF 1
#define HAVE_TRUNC 1
#define HAVE_TRUNCF 1
#define HAVE_FENV_H 1
#define HAVE_LIBM 1
#define HAVE_FCNTL_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_MMAN_H 1
#define HAVE_MMAP 1
#define HAVE_MPROTECT 1
#define HAVE_MUNMAP 1
#define HAVE_MMAP_ANONYMOUS 1
#define HAVE_STDINT_H 1
#define HAVE_UNISTD_H 1
#define HAVE_BYTESWAP_H 1
#define HAVE_PTHREADS 1
#define HOST_FLOAT_FORMAT IEEE_FLOAT_FORMAT
#define SIZEOF_DOUBLE 8
#define SIZEOF_FLOAT 4
#define SIZEOF_INT 4
#define SIZEOF_LONG 8
#define SIZEOF_LONG_LONG 8
#define SIZEOF_LONG_DOUBLE 16
#define SIZEOF_SHORT 2
#define SIZEOF_VOID_P 8
#define STDC_HEADERS 1
#define TIME_WITH_SYS_TIME 1
#define KP_MACOS_OPS 1
#endif
