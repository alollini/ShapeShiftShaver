/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: the POSIX calls of pp_win.h and sys/socket.h, on Windows. Each does what the engine asks of it and no
 * more; a refusal comes back as an errno the engine knows. */
#define _CRT_RAND_S
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define PP_FOLDER 0x100000 /* as in pp_win.h, which cannot be read together with windows.h */
#define PP_SOCKET 0x200000
#define O_DIRECTORY 0x10000000
#define SOCK(fd) ((SOCKET)((fd) - PP_SOCKET))

/* MinGW's fmaf() rounds twice (vmaddfp and vnmsubfp left to the interpreter: 134 cases of SSS's probe wrong in the last place),
 * its fma() is wrong when the product is next to nothing: a program's own functions are taken before its library's. */
uint64_t pp_fma_bits(uint64_t a, uint64_t c, uint64_t b, uint32_t *mxcsr) __attribute__((sysv_abi)); /* fma-bits.c */
typedef union { double d; uint64_t u; } Bits;
double fma(double a, double c, double b) {
    Bits x = {a}, y = {c}, z = {b}, r;
    if (!(a - a == 0 && c - c == 0)) /* an infinity, or not a number */
        return a * c + b;
    if (b - b != 0) /* here a * c may be too large for a double, and is no infinity for that */
        return b + b;
    uint32_t mxcsr = __builtin_ia32_stmxcsr();
    r.u = pp_fma_bits(x.u, y.u, z.u, &mxcsr);
    __builtin_ia32_ldmxcsr(mxcsr);
    return r.d;
}
float fmaf(float a, float c, float b) { /* to nearest: the product is exact, the sum made odd if it lost something */
    double p = (double)a * c, t, lost;
    Bits s = {p + b};
    t = s.d - p, lost = (p - (s.d - t)) + (b - t);
    if ((lost > 0 || lost < 0) && !(s.u & 1)) /* not for an infinity: there it is not a number */
        s.u += (lost > 0) == (s.d > 0) ? 1 : UINT64_MAX;
    return (float)s.d;
}

static int fail(int e) { return errno = e, -1; }
static int win_fail(void) {
    switch (GetLastError()) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return fail(ENOENT);
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS: return fail(EEXIST);
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION: return fail(EACCES);
    case ERROR_LOCK_VIOLATION: return fail(EAGAIN);
    case ERROR_DISK_FULL: return fail(ENOSPC);
    default: return fail(EIO);
    }
}

/* ---- files and folders ---------------------------------------------------------------------------------------- */

static char *folder[64];
static CRITICAL_SECTION folders;
__attribute__((constructor)) static void start(void) {
    WSADATA w;
    InitializeCriticalSection(&folders);
    WSAStartup(MAKEWORD(2, 2), &w);
    _fmode = _O_BINARY; /* no line-end translation, in any file */
}
static int within(char out[4 * MAX_PATH], int dir, const char *name) {
    unsigned i = (unsigned)(dir - PP_FOLDER);
    if (i >= 64 || !folder[i])
        return fail(EBADF);
    return snprintf(out, 4 * MAX_PATH, "%s\\%s", folder[i], name) < 4 * MAX_PATH ? 0 : fail(ENAMETOOLONG);
}
static int open_folder(const char *path) {
    DWORD a = GetFileAttributesA(path);
    if (a == INVALID_FILE_ATTRIBUTES)
        return win_fail();
    if (!(a & FILE_ATTRIBUTE_DIRECTORY))
        return fail(ENOTDIR);
    int fd = -1;
    EnterCriticalSection(&folders);
    for (int i = 0; i < 64 && fd < 0; i++)
        if (!folder[i] && (folder[i] = _strdup(path)))
            fd = PP_FOLDER + i;
    LeaveCriticalSection(&folders);
    return fd < 0 ? fail(EMFILE) : fd;
}
int pp_open(const char *path, int flags, ...) {
    path += *path == '/' && path[1] && path[2] == ':'; /* "/C:/...": a path from the root, as upstream wants them */
    if (flags & O_DIRECTORY)
        return open_folder(path);
    return _open(path, flags | _O_BINARY, _S_IREAD | _S_IWRITE);
}
int pp_openat(int dir, const char *name, int flags, ...) {
    char path[4 * MAX_PATH];
    return within(path, dir, name) ? -1 : pp_open(path, flags);
}
static int net(int r) { /* a Winsock answer: its error as an errno */
    if (r != SOCKET_ERROR)
        return r;
    switch (WSAGetLastError()) {
    case WSAEWOULDBLOCK: return fail(EAGAIN);
    case WSAEINPROGRESS: return fail(EINPROGRESS);
    case WSAEINTR: return fail(EINTR);
    case WSAEMSGSIZE: return fail(EMSGSIZE);
    case WSAECONNREFUSED: return fail(ECONNREFUSED);
    case WSAECONNRESET: return fail(ECONNRESET);
    case WSAETIMEDOUT: return fail(ETIMEDOUT);
    case WSAEACCES: return fail(EACCES);
    default: return fail(EIO);
    }
}
int pp_close(int fd) {
    if (fd >= PP_SOCKET)
        return net(closesocket(SOCK(fd)));
    if (fd < PP_FOLDER)
        return _close(fd);
    EnterCriticalSection(&folders);
    free(folder[fd - PP_FOLDER]);
    folder[fd - PP_FOLDER] = NULL;
    LeaveCriticalSection(&folders);
    return 0;
}
ssize_t pp_read(int fd, void *p, size_t n) {
    return fd >= PP_SOCKET ? net(recv(SOCK(fd), p, (int)n, 0)) : _read(fd, p, (unsigned)n);
}
ssize_t pp_write(int fd, const void *p, size_t n) {
    return fd >= PP_SOCKET ? net(send(SOCK(fd), p, (int)n, 0)) : _write(fd, p, (unsigned)n);
}
ssize_t pp_pread(int fd, void *p, size_t n, int64_t at) {
    OVERLAPPED o = {.Offset = (DWORD)at, .OffsetHigh = (DWORD)(at >> 32)};
    DWORD done = 0;
    if (ReadFile((HANDLE)_get_osfhandle(fd), p, (DWORD)min(n, 1u << 30), &done, &o) || GetLastError() == ERROR_HANDLE_EOF)
        return done;
    return win_fail();
}
ssize_t pp_pwrite(int fd, const void *p, size_t n, int64_t at) {
    OVERLAPPED o = {.Offset = (DWORD)at, .OffsetHigh = (DWORD)(at >> 32)};
    DWORD done = 0;
    return WriteFile((HANDLE)_get_osfhandle(fd), p, (DWORD)min(n, 1u << 30), &done, &o) ? (ssize_t)done : win_fail();
}
int pp_fsync(int fd) {
    if (fd >= PP_FOLDER)
        return 0; /* a folder's entries: NTFS keeps its own journal of them */
    return FlushFileBuffers((HANDLE)_get_osfhandle(fd)) ? 0 : win_fail();
}
int pp_ftruncate(int fd, int64_t bytes) {
    int e = _chsize_s(fd, bytes);
    return e ? fail(e) : 0;
}
int pp_fstat(int fd, struct stat *st) {
    return fd >= PP_FOLDER ? stat(folder[fd - PP_FOLDER], st) : fstat(fd, st);
}
int pp_fstatat(int dir, const char *name, struct stat *st, int flags) {
    char path[4 * MAX_PATH];
    (void)flags;
    return within(path, dir, name) ? -1 : stat(path, st);
}
int pp_unlinkat(int dir, const char *name, int flags) {
    char path[4 * MAX_PATH];
    (void)flags;
    return within(path, dir, name) ? -1 : _unlink(path);
}
static int move(const char *from, const char *to, DWORD how) {
    return MoveFileExA(from, to, how | MOVEFILE_WRITE_THROUGH) ? 0 : win_fail();
}
int pp_rename(const char *from, const char *to) { return move(from, to, MOVEFILE_REPLACE_EXISTING); }
int pp_rename_new(const char *from, const char *to) { return move(from, to, 0); }
int pp_renameat(int d1, const char *from, int d2, const char *to) {
    char a[4 * MAX_PATH], b[4 * MAX_PATH];
    return within(a, d1, from) || within(b, d2, to) ? -1 : pp_rename(a, b);
}
int pp_copy(const char *from, const char *to) { return CopyFileA(from, to, TRUE) ? 0 : win_fail(); }
/* A second name for a file, refused when that name is taken; a copy where the disk has no such names (exFAT). */
int pp_link(const char *from, const char *to) {
    if (CreateHardLinkA(to, from, NULL) || (GetLastError() != ERROR_ALREADY_EXISTS && CopyFileA(from, to, TRUE)))
        return 0;
    return win_fail();
}
int pp_linkat(int d1, const char *from, int d2, const char *to, int flags) {
    char a[4 * MAX_PATH], b[4 * MAX_PATH];
    (void)flags;
    return within(a, d1, from) || within(b, d2, to) ? -1 : pp_link(a, b);
}
/* The dates of a file: t[0] when it was read, t[1] when it was written; now, or as they are (pp_win.h). */
int pp_utimens(const char *path, const struct timespec t[2]) {
    HANDLE h = CreateFileA(path, FILE_WRITE_ATTRIBUTES, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    FILETIME f[2], now;
    if (h == INVALID_HANDLE_VALUE)
        return win_fail();
    GetSystemTimeAsFileTime(&now);
    for (int i = 0; i < 2; i++) {
        uint64_t v = ((uint64_t)t[i].tv_sec + 11644473600u) * 10000000u + (uint64_t)t[i].tv_nsec / 100; /* since 1601 */
        f[i] = t[i].tv_nsec == 0x3fffffff ? now : (FILETIME){(DWORD)v, (DWORD)(v >> 32)};
    }
    int e = SetFileTime(h, NULL, t[0].tv_nsec == 0x3ffffffe ? NULL : &f[0], t[1].tv_nsec == 0x3ffffffe ? NULL : &f[1]) ? 0 : win_fail();
    CloseHandle(h);
    return e;
}
struct statvfs { unsigned long f_frsize; unsigned long long f_blocks, f_bfree, f_bavail, f_files, f_ffree; }; /* sys/statvfs.h */
int pp_statvfs(const char *path, struct statvfs *v) {
    ULARGE_INTEGER mine, all, left;
    if (!GetDiskFreeSpaceExA(path, &mine, &all, &left))
        return win_fail();
    *v = (struct statvfs){4096, all.QuadPart / 4096, left.QuadPart / 4096, mine.QuadPart / 4096, 1000000, 1000000};
    return 0;
}
int pp_flock(int fd, int how) {
    OVERLAPPED o = {0};
    DWORD f = (how & 2 ? LOCKFILE_EXCLUSIVE_LOCK : 0) | (how & 4 ? LOCKFILE_FAIL_IMMEDIATELY : 0);
    return LockFileEx((HANDLE)_get_osfhandle(fd), f, 0, 1, 0, &o) ? 0 : win_fail();
}
/* A folder of the user's own is private on Windows by its access list, not by mode bits. */
int pp_lstat(const char *path, struct stat *st) {
    int e = stat(path, st);
    st->st_mode &= ~077;
    return e;
}
char *pp_realpath(const char *path, char *out) { /* with "/", which Windows takes too */
    out = _fullpath(out, path, out ? MAX_PATH : 0);
    for (char *p = out; p && *p; p++)
        *p = *p == '\\' ? '/' : *p;
    return out;
}
char *pp_mkdtemp(char *name) { return _mktemp(name) && !_mkdir(name) ? name : NULL; }
/* The one system file the engine reads: the network's name servers, which Windows keeps elsewhere. */
FILE *pp_fopen(const char *path, const char *mode) {
    if (strcmp(path, "/etc/resolv.conf"))
        return fopen(path, mode);
    ULONG n = 0;
    GetNetworkParams(NULL, &n);
    FIXED_INFO *i = n ? malloc(n) : NULL;
    FILE *f = i && !GetNetworkParams(i, &n) ? tmpfile() : NULL;
    for (IP_ADDR_STRING *a = f ? &i->DnsServerList : NULL; a; a = a->Next)
        if (*a->IpAddress.String)
            fprintf(f, "nameserver %s\n", a->IpAddress.String);
    if (f)
        rewind(f);
    free(i);
    return f;
}
void pp_arc4random_buf(void *p, size_t n) {
    for (unsigned v; n; n--, p = (char *)p + 1)
        *(uint8_t *)p = rand_s(&v) ? 0 : (uint8_t)v; /* rand_s: the system's own generator */
}
uint32_t pp_arc4random(void) {
    uint32_t v;
    pp_arc4random_buf(&v, sizeof v);
    return v;
}

/* ---- memory ----------------------------------------------------------------------------------------------------- */

static DWORD protection(int prot) {
    return prot & 4 ? prot & 2 ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ : prot & 2 ? PAGE_READWRITE : prot ? PAGE_READONLY : PAGE_NOACCESS;
}
void *pp_mmap(void *at, size_t n, int prot, int flags, int fd, int64_t off) {
    (void)at, (void)flags;
    if (fd >= 0 && n > 64u << 20) { /* a file is read whole: the firmware, not a disk */
        errno = ENOTSUP;
        return (void *)-1;
    }
    void *p = VirtualAlloc(NULL, n, MEM_RESERVE | (prot ? MEM_COMMIT : 0), protection(fd >= 0 ? prot | 2 : prot));
    if (!p) {
        errno = ENOMEM;
        return (void *)-1;
    }
    for (size_t done = 0; fd >= 0 && done < n;) {
        ssize_t r = pp_pread(fd, (char *)p + done, n - done, off + (int64_t)done);
        if (r <= 0)
            break; /* past its end: zeros, as POSIX */
        done += (size_t)r;
    }
    return p;
}
int pp_munmap(void *p, size_t n) {
    (void)n;
    return VirtualFree(p, 0, MEM_RELEASE) ? 0 : fail(EINVAL);
}
int pp_mprotect(void *p, size_t n, int prot) {
    DWORD old;
    if (prot && !VirtualAlloc(p, n, MEM_COMMIT, protection(prot)))
        return fail(ENOMEM);
    return VirtualProtect(p, n, protection(prot), &old) || !prot ? 0 : fail(EINVAL);
}

/* ---- time and restart --------------------------------------------------------------------------------------------- */

long pp_gmtoff(void) {
    time_t now = time(NULL);
    struct tm utc = *gmtime(&now);
    utc.tm_isdst = -1;
    return (long)(now - mktime(&utc));
}
int pp_program_path(char *out, unsigned n) { return (int)GetModuleFileNameA(NULL, out, n); }
/* Windows joins the arguments in one line: those with a space need their quotes. */
int pp_execv(const char *path, char *const *argv) {
    char line[32768] = "";
    size_t n = 0;
    for (; *argv && n < sizeof line; argv++)
        n += (size_t)snprintf(line + n, sizeof line - n, "\"%s\" ", *argv);
    STARTUPINFOA s = {.cb = sizeof s};
    PROCESS_INFORMATION p;
    if (n >= sizeof line || !CreateProcessA(path, line, NULL, NULL, FALSE, 0, NULL, NULL, &s, &p))
        return win_fail();
    _exit(0);
}

/* ---- sockets ------------------------------------------------------------------------------------------------------- */

static int numbered(SOCKET s) { return s == INVALID_SOCKET ? net(SOCKET_ERROR) : (int)s + PP_SOCKET; }
/* A socket with a name (AF_UNIX), for the channel of Ptolemy Tools: here one of 127.0.0.1, which takes only the callers that this
 * very program has started, known by their ports. One at a time. */
static SOCKET named = INVALID_SOCKET;
static struct sockaddr_in named_at;
static volatile LONG caller[8];
static int own_port(SOCKET s, struct sockaddr_in *a) {
    int n = sizeof *a;
    *a = (struct sockaddr_in){.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    return bind(s, (struct sockaddr *)a, n) ? SOCKET_ERROR : getsockname(s, (struct sockaddr *)a, &n);
}
int pp_socket(int family, int type, int protocol) { return numbered(socket(family == AF_UNIX ? AF_INET : family, type, protocol)); }
int pp_socket_flags(int fd) {
    u_long yes = 1;
    return fd >= PP_SOCKET ? net(ioctlsocket(SOCK(fd), FIONBIO, &yes)) : 0;
}
int pp_bind(int fd, const struct sockaddr *a, int n) {
    return net(a->sa_family == AF_UNIX ? own_port(named = SOCK(fd), &named_at) : bind(SOCK(fd), a, n));
}
int pp_listen(int fd, int waiting) { return net(listen(SOCK(fd), waiting)); }
int pp_accept(int fd, struct sockaddr *a, int *n) {
    if (SOCK(fd) != named)
        return numbered(accept(SOCK(fd), a, n));
    struct sockaddr_in its = {0};
    int size = sizeof its;
    SOCKET s = accept(named, (struct sockaddr *)&its, &size);
    for (int i = 0; i < 8; i++)
        if (its.sin_port && InterlockedCompareExchange(&caller[i], 0, its.sin_port) == its.sin_port)
            return numbered(s);
    closesocket(s);
    return fail(EACCES);
}
int pp_connect(int fd, const struct sockaddr *a, int n) {
    if (a->sa_family == AF_UNIX) {
        static volatile LONG turn;
        struct sockaddr_in me;
        if (own_port(SOCK(fd), &me))
            return net(SOCKET_ERROR);
        InterlockedExchange(&caller[InterlockedIncrement(&turn) & 7], me.sin_port);
        a = (struct sockaddr *)&named_at, n = sizeof named_at;
    }
    int r = net(connect(SOCK(fd), a, n));
    return r && errno == EAGAIN ? fail(EINPROGRESS) : r;
}
ssize_t pp_recvfrom(int fd, void *p, size_t n, struct sockaddr *a, int *l) { return net(recvfrom(SOCK(fd), p, (int)n, 0, a, l)); }
ssize_t pp_sendto(int fd, const void *p, size_t n, const struct sockaddr *a, int l) { return net(sendto(SOCK(fd), p, (int)n, 0, a, l)); }
int pp_getsockname(int fd, struct sockaddr *a, int *n) { return net(getsockname(SOCK(fd), a, n)); }
int pp_shutdown(int fd, int how) { return net(shutdown(SOCK(fd), how)); }
int pp_getsockopt(int fd, int level, int name, void *v, int *n) { return net(getsockopt(SOCK(fd), level, name, v, n)); }
int pp_setsockopt(int fd, int level, int name, const void *v, int n) {
    if (name == 0x50505902) /* SO_NOSIGPIPE: Windows never sends that signal */
        return 0;
    DWORD ms;
    if (name == SO_RCVTIMEO || name == SO_SNDTIMEO) { /* milliseconds here */
        const struct timeval *t = v;
        ms = (DWORD)(t->tv_sec * 1000 + t->tv_usec / 1000);
        v = &ms, n = sizeof ms;
    }
    return net(setsockopt(SOCK(fd), level, name, v, n));
}
int pp_pton(int family, const char *text, void *out) { return inet_pton(family, text, out); }
typedef struct { int fd; short events, revents; } Poll; /* sys/socket.h's struct pollfd */
int pp_poll(Poll *p, unsigned n, int ms) {
    WSAPOLLFD w[256];
    unsigned k = 0, at[256];
    for (unsigned i = 0; i < n; i++) {
        p[i].revents = 0;
        if (p[i].fd >= PP_SOCKET && k < 256)
            w[k] = (WSAPOLLFD){.fd = SOCK(p[i].fd), .events = p[i].events}, at[k++] = i;
    }
    if (!k) {
        if (ms > 0)
            Sleep((DWORD)ms);
        return 0;
    }
    int r = net(WSAPoll(w, k, ms));
    for (unsigned i = 0; r > 0 && i < k; i++)
        p[at[i]].revents = w[i].revents | (w[i].revents & (POLLERR | POLLHUP) ? w[i].events & POLLIN : 0); /* pp_compat.h */
    return r;
}
/* Two sockets joined over 127.0.0.1; the listening one lives a moment and takes one caller, checked to be ours. */
int pp_pipe(int fd[2]) {
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)}, b, c;
    int n = sizeof a, m = sizeof c;
    SOCKET l = socket(AF_INET, SOCK_STREAM, 0), w = socket(AF_INET, SOCK_STREAM, 0), r = INVALID_SOCKET;
    if (!bind(l, (struct sockaddr *)&a, sizeof a) && !listen(l, 1) && !getsockname(l, (struct sockaddr *)&a, &n) &&
        !connect(w, (struct sockaddr *)&a, sizeof a) && !getsockname(w, (struct sockaddr *)&b, &m))
        r = accept(l, (struct sockaddr *)&c, &n);
    int e = WSAGetLastError();
    closesocket(l);
    if (r == INVALID_SOCKET || c.sin_port != b.sin_port) {
        closesocket(w);
        closesocket(r);
        WSASetLastError(e);
        return net(SOCKET_ERROR);
    }
    BOOL yes = 1;
    setsockopt(w, IPPROTO_TCP, TCP_NODELAY, (char *)&yes, sizeof yes);
    fd[0] = numbered(r), fd[1] = numbered(w);
    return 0;
}
