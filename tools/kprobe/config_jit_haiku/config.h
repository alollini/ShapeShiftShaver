/* Minimal config.h: Haiku x86-64 (r80), PowerPC JIT as in the program there:
   the Intel-Mac precompiled ops, no address 0 (SSS_NOZERO): guest address ==
   host address except low memory and kernel data, redirected to a block below
   2 GB. Test use only. */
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
#define SSS_NOZERO 1
#endif
