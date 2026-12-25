/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: the POSIX calls upstream's plain C makes and Windows (MinGW) lacks. pp_compat.h includes it first in
 * every file; pp_win.c does the work, and it alone sees windows.h, whose names would clash with the engine's.
 * A descriptor is a file of the C library, or an open folder (from PP_FOLDER: only its path is kept), or a Winsock
 * socket (from PP_SOCKET): read, write, close and poll tell them apart by the number. */
#pragma once
#include <direct.h>
#include <io.h>
#include <process.h>
#include <signal.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#define PP_FOLDER 0x100000
#define PP_SOCKET 0x200000

/* Files. Names are UTF-8: the program's manifest says so to Windows (as ShapeShiftShaver's). */
#define O_CLOEXEC _O_NOINHERIT
#define O_NOFOLLOW 0
#define O_NONBLOCK 0
#define O_DIRECTORY 0x10000000
#define F_SETFD 2
#define F_SETFL 4
#define FD_CLOEXEC 1
#define LOCK_EX 2
#define LOCK_NB 4
#ifndef EWOULDBLOCK
#define EWOULDBLOCK EAGAIN
#endif
#define ESHUTDOWN 108
int pp_open(const char *path, int flags, ...);
int pp_openat(int folder, const char *name, int flags, ...);
int pp_close(int fd);
ssize_t pp_read(int fd, void *p, size_t n);
ssize_t pp_write(int fd, const void *p, size_t n);
ssize_t pp_pread(int fd, void *p, size_t n, int64_t at);
ssize_t pp_pwrite(int fd, const void *p, size_t n, int64_t at);
int pp_fsync(int fd);
int pp_ftruncate(int fd, int64_t bytes);
int pp_fstat(int fd, struct stat *st);
int pp_fstatat(int folder, const char *name, struct stat *st, int flags);
int pp_unlinkat(int folder, const char *name, int flags);
int pp_renameat(int from_folder, const char *from, int to_folder, const char *to);
int pp_linkat(int from_folder, const char *from, int to_folder, const char *to, int flags);
int pp_rename(const char *from, const char *to); /* replaces the target, as POSIX does */
int pp_link(const char *from, const char *to);
int pp_flock(int fd, int how);
int pp_socket_flags(int fd); /* fcntl F_SETFL O_NONBLOCK */
int pp_lstat(const char *path, struct stat *st);
char *pp_realpath(const char *path, char *out);
char *pp_mkdtemp(char *name);
FILE *pp_fopen(const char *path, const char *mode);
static inline int pp_mkdir(const char *path) { return _mkdir(path); }
static inline int pp_access(const char *path, int how) { return _access(path, how & 6); } /* no right to run a file here */
#define AT_FDCWD (-100)
#define UTIME_NOW 0x3fffffff
#define UTIME_OMIT 0x3ffffffe
int pp_utimens(const char *path, const struct timespec t[2]);
uint32_t pp_arc4random(void);
void pp_arc4random_buf(void *p, size_t n);

/* Memory: address space first, pages when they are asked for. */
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_PRIVATE 2
#define MAP_ANON 0x20
#define MAP_ANONYMOUS MAP_ANON
#define MAP_NORESERVE 0x4000
#define MAP_FAILED ((void *)-1)
void *pp_mmap(void *at, size_t n, int prot, int flags, int fd, int64_t off);
int pp_munmap(void *p, size_t n);
int pp_mprotect(void *p, size_t n, int prot);

/* Time. Windows' struct tm has no offset from UTC: the one place that reads it gets it from a function. */
long pp_gmtoff(void);
#define tm_gmtoff tm_isdst * 0 + pp_gmtoff()
#define localtime_r(t, out) (localtime_s(out, t) ? NULL : (out))
#define setenv(name, value, always) ((always) || !getenv(name) ? _putenv_s(name, value) : 0)
#define unsetenv(name) _putenv_s(name, "")

/* MinGW's threads wait by the wall clock alone, in milliseconds: the engine's waits, by the monotonic clock, become
 * waits for the time that is left, rounded up so that none turns into a busy loop. */
static inline int pp_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    int64_t ms = ((until->tv_sec - t.tv_sec) * 1000000000ll + until->tv_nsec - t.tv_nsec + 999999) / 1000000;
    if (ms <= 0)
        return ETIMEDOUT;
    t.tv_sec = ms / 1000, t.tv_nsec = ms % 1000 * 1000000;
    return pthread_cond_timedwait_relative_np(c, m, &t);
}
#define pthread_cond_timedwait pp_cond_timedwait
#define pthread_condattr_setclock(a, clock) 0

/* Signals: only the two that end a program exist. */
#ifndef SIGUSR1
#define SIGUSR1 30
#define SIGUSR2 31
#endif
struct sigaction {
    void (*sa_handler)(int);
    int sa_mask, sa_flags;
};
static inline int sigaction(int s, const struct sigaction *a, void *old) {
    (void)old;
    return s == SIGINT || s == SIGTERM ? (signal(s, a->sa_handler), 0) : 0;
}
#undef sigemptyset
#define sigemptyset(m) (*(m) = 0)

/* Other programs: upstream starts only macOS's own tools (hdiutil, diskutil, authopen). None here. */
typedef int posix_spawn_file_actions_t;
#define posix_spawn_file_actions_init(a) (*(a) = 0)
#define posix_spawn_file_actions_adddup2(a, from, to) (void)(from)
#define posix_spawn_file_actions_addclose(a, fd) (void)(fd)
#define posix_spawn_file_actions_destroy(a) (void)(a)
#define posix_spawnp(pid, name, a, attributes, argv, env) ((void)(argv), *(pid) = -1, ENOENT)
#define waitpid(pid, status, options) ((void)(pid), *(status) = -1)
#define WIFEXITED(s) 0
#define WEXITSTATUS(s) 1
int pp_execv(const char *path, char *const *argv); /* the restart */
int pp_program_path(char *out, unsigned n);

/* The engine's names for all this; macros, so that a later MinGW may have functions of these names. */
#define open pp_open
#define openat pp_openat
#define close pp_close
#define read pp_read
#define write pp_write
#define fsync pp_fsync
#undef ftruncate
#define ftruncate pp_ftruncate
#undef fstat
#define fstat pp_fstat
#define rename pp_rename
#define fopen pp_fopen
#define execv pp_execv
#define mkdir(path, mode) pp_mkdir(path)
#undef access
#define access pp_access
#define chmod(path, mode) 0 /* a file made read-only could not be removed any more */
#define utimensat(folder, path, t, flags) pp_utimens(path, t)
#define pread pp_pread
#define pwrite pp_pwrite
#define fstatat pp_fstatat
#define unlinkat pp_unlinkat
#define renameat pp_renameat
#define linkat pp_linkat
#define link pp_link
#define flock pp_flock
#define lstat pp_lstat
#define realpath pp_realpath
#define mkdtemp pp_mkdtemp
#define arc4random pp_arc4random
#define arc4random_buf pp_arc4random_buf
#define mmap pp_mmap
#define munmap pp_munmap
#define mprotect pp_mprotect
#define getuid() 0
#define getpagesize() 4096
#define chown(path, user, group) 0
