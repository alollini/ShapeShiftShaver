/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: sockets for Windows, with Winsock's numbers and layouts but without its header (see pp_win.h). */
#pragma once
#include <stdint.h>
#include <sys/types.h>
#define AF_UNIX 1
#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define IPPROTO_ICMP 1
#define IPPROTO_TCP 6
#define TCP_NODELAY 1
#define INADDR_LOOPBACK 0x7f000001
#define SOL_SOCKET 0xffff
#define SO_LINGER 0x80
#define SO_ERROR 0x1007
#define SO_TYPE 0x1008
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006
#define SHUT_WR 1
#define MSG_DONTWAIT 0 /* the engine's sockets never wait: fcntl(O_NONBLOCK) */
#define POLLERR 1
#define POLLHUP 2
#define POLLNVAL 4
#define POLLOUT 0x10
#define POLLIN 0x300
typedef int socklen_t;
typedef unsigned nfds_t;
struct pollfd { int fd; short events, revents; };
struct in_addr { uint32_t s_addr; };
struct sockaddr { uint16_t sa_family; char sa_data[14]; };
struct sockaddr_in { uint16_t sin_family, sin_port; struct in_addr sin_addr; char sin_zero[8]; };
struct sockaddr_un { uint16_t sun_family; char sun_path[108]; };
struct linger { uint16_t l_onoff, l_linger; };
static inline uint16_t htons(uint16_t v) { return __builtin_bswap16(v); }
static inline uint16_t ntohs(uint16_t v) { return __builtin_bswap16(v); }
static inline uint32_t htonl(uint32_t v) { return __builtin_bswap32(v); }
static inline uint32_t ntohl(uint32_t v) { return __builtin_bswap32(v); }
int pp_socket(int family, int type, int protocol);
int pp_bind(int fd, const struct sockaddr *a, socklen_t n);
int pp_listen(int fd, int waiting);
int pp_accept(int fd, struct sockaddr *a, socklen_t *n);
int pp_connect(int fd, const struct sockaddr *a, socklen_t n);
int pp_shutdown(int fd, int how);
ssize_t pp_recvfrom(int fd, void *p, size_t n, struct sockaddr *a, socklen_t *l);
ssize_t pp_sendto(int fd, const void *p, size_t n, const struct sockaddr *a, socklen_t l);
int pp_getsockname(int fd, struct sockaddr *a, socklen_t *n);
int pp_getsockopt(int fd, int level, int name, void *v, socklen_t *n);
int pp_setsockopt(int fd, int level, int name, const void *v, socklen_t n);
int pp_pton(int family, const char *text, void *out);
int pp_poll(struct pollfd *p, unsigned n, int ms);
int pp_pipe(int fd[2]); /* two joined sockets: Windows' own pipes cannot be waited for beside sockets */
#define socket pp_socket
#define bind pp_bind
#define listen pp_listen
#define accept pp_accept
#define connect pp_connect
#define shutdown pp_shutdown
#define recvfrom(fd, p, n, flags, a, l) pp_recvfrom(fd, p, n, a, l)
#define sendto(fd, p, n, flags, a, l) pp_sendto(fd, p, n, a, l)
#define getsockopt pp_getsockopt
#define setsockopt pp_setsockopt
#define inet_pton pp_pton
#define poll pp_poll
#define pipe pp_pipe
#define getsockname pp_getsockname
/* functions, not macros: the engine has members of these names */
static inline ssize_t send(int fd, const void *p, size_t n, int flags) { return (void)flags, pp_write(fd, p, n); }
static inline ssize_t recv(int fd, void *p, size_t n, int flags) { return (void)flags, pp_read(fd, p, n); }
/* A descriptor handed over by macOS's authopen: never here, the types alone, so that block.c compiles. */
#define SCM_RIGHTS 1
struct iovec { void *iov_base; size_t iov_len; };
struct msghdr { struct iovec *msg_iov; int msg_iovlen; void *msg_control; size_t msg_controllen; };
struct cmsghdr { size_t cmsg_len; int cmsg_level, cmsg_type; };
#define CMSG_SPACE(n) (sizeof(struct cmsghdr) + (n))
#define CMSG_LEN(n) CMSG_SPACE(n)
#define CMSG_DATA(c) ((void *)((c) + 1))
#define CMSG_FIRSTHDR(m) ((struct cmsghdr *)(m)->msg_control)
#define socketpair(family, type, protocol, pair) ((void)(pair), -1)
#define recvmsg(fd, m, flags) ((void)(fd), (void)(m), (ssize_t)-1)
