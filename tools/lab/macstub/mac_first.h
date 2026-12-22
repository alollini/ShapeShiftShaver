#pragma once
#include <stdint.h>
#include <pthread.h>
#include <string.h>
#include <byteswap.h>
#include <sys/types.h>
extern "C" { void memset_pattern4(void *, const void *, size_t); size_t strlcpy(char *, const char *, size_t) noexcept(true); }
enum { QOS_CLASS_USER_INTERACTIVE = 0x21, QOS_CLASS_USER_INITIATED = 0x19 };
extern "C" { int pthread_set_qos_class_self_np(int, int); int pthread_cond_timedwait_relative_np(pthread_cond_t *, pthread_mutex_t *, const struct timespec *); int pthread_main_np(void); int pthread_threadid_np(pthread_t, uint64_t *); }
#define F_FULLFSYNC 51
#define F_RDAHEAD 45
#define F_NOCACHE 48
#define O_EXLOCK 0x20
static inline int pthread_setname_np(const char *) { return 0; }
#define O_SHLOCK 0x10
#define RENAME_EXCL 4
#define MAP_JIT 0x800
extern "C" { void pthread_jit_write_protect_np(int); int renamex_np(const char *, const char *, unsigned); }
extern "C++" ssize_t getxattr(const char *, const char *, void *, size_t, uint32_t, int);
