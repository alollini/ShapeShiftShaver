/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: what upstream's plain C uses from macOS, for the other systems. Included first in every file by the
 * build (-include), so that upstream's sources stay as they are and its new versions merge without work. */
#pragma once
#ifndef __APPLE__
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include "win/pp_win.h"
#endif

/* Time in nanoseconds. macOS's CLOCK_UPTIME_RAW stops while the computer sleeps: so does Linux's CLOCK_MONOTONIC. */
#define CLOCK_UPTIME_RAW CLOCK_MONOTONIC
static inline uint64_t clock_gettime_nsec_np(clockid_t c) {
    struct timespec t;
    clock_gettime(c, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
/* A thread's name: here for the calling thread, 15 characters at most (the end of upstream's dotted names). */
static inline int pp_setname(const char *n) {
    const char *dot = strrchr(n, '.');
    char s[16];
    snprintf(s, sizeof s, "%s", dot ? dot + 1 : n);
    return pthread_setname_np(pthread_self(), s);
}
#define pthread_setname_np(n) pp_setname(n)
/* Written through to the disk: fsync does it here, macOS needs F_FULLFSYNC. */
#ifndef F_FULLFSYNC
#define F_FULLFSYNC 0x50505901
#endif
#ifdef _WIN32
static inline int pp_fcntl(int fd, int cmd, long arg) {
    (void)arg; /* F_SETFD: nothing to keep from other programs, none is started */
    return cmd == F_FULLFSYNC ? fsync(fd) : cmd == F_SETFL ? pp_socket_flags(fd) : 0;
}
#else
static inline int pp_fcntl(int fd, int cmd, long arg) { return cmd == F_FULLFSYNC ? fsync(fd) : fcntl(fd, cmd, arg); }
#endif
#define PP_FCNTL3(fd, cmd, arg, ...) pp_fcntl(fd, cmd, (long)(arg))
#define fcntl(...) PP_FCNTL3(__VA_ARGS__, 0, 0)
/* A write to a connection the other side closed: no signal. Linux: main() ignores SIGPIPE, this option does nothing;
 * Windows has no such signal, and pp_win.c passes over this number. */
#ifdef _WIN32
#define SO_NOSIGPIPE 0x50505902
#elif !defined(SO_NOSIGPIPE)
#define SO_NOSIGPIPE SO_KEEPALIVE
#endif
/* A socket with an error waiting (nobody listens at the other end) also counts as readable on macOS; here it is POLLERR
 * alone, and upstream's network thread, which looks for POLLIN, would turn without rest for 30 s. Windows: pp_win.c. */
#ifndef _WIN32
#include <poll.h>
static inline int pp_poll(struct pollfd *p, nfds_t n, int ms) {
    int r = poll(p, n, ms);
    for (nfds_t i = 0; r > 0 && i < n; i++)
        if (p[i].revents & (POLLERR | POLLHUP))
            p[i].revents |= p[i].events & POLLIN;
    return r;
}
#define poll pp_poll
#endif
/* A rename that never replaces a file. */
#define RENAME_EXCL 4
#ifdef _WIN32
int pp_rename_new(const char *from, const char *to);
#define renamex_np(from, to, flags) pp_rename_new(from, to)
#else
static inline int renamex_np(const char *from, const char *to, unsigned flags) {
    return renameat2(AT_FDCWD, from, AT_FDCWD, to, flags & RENAME_EXCL ? RENAME_NOREPLACE : 0);
}
#endif
static inline char *dirname_r(const char *path, char *out) {
    const char *s = strrchr(path, '/');
    if (!s)
        return strcpy(out, ".");
    size_t n = s == path ? 1 : (size_t)(s - path);
    memcpy(out, path, n);
    out[n] = 0;
    return out;
}
#endif

/* macOS's flag for memory where a program writes code to run; elsewhere asking for all three rights is enough. */
#ifndef _WIN32
#include <sys/mman.h>
#endif
#ifndef MAP_JIT
#define MAP_JIT 0
#endif
