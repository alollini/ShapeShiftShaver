#ifndef _LIBSLIRP_H
#define _LIBSLIRP_H

#ifdef _WIN32
#ifdef __MINGW32__
#if _WIN32_WINNT < 0x501
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x501
#endif
#endif
#include <winsock2.h>
#ifdef __MINGW32__
#include <WS2tcpip.h>
#endif
int inet_aton(const char *cp, struct in_addr *ia);
#else
#include <sys/select.h>
#include <arpa/inet.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

int slirp_init(void);

int slirp_select_fill(int *pnfds, 
					  fd_set *readfds, fd_set *writefds, fd_set *xfds);

void slirp_select_poll(fd_set *readfds, fd_set *writefds, fd_set *xfds);

int slirp_is_quiet(void);
void slirp_tcp_summary(unsigned *conns, unsigned *to_guest, unsigned *guest_wnd, unsigned *to_host,
					   unsigned *connecting);	/* ShapeShiftShaver: nothing for slirp's timers */

void slirp_input(const uint8 *pkt, int pkt_len);

/* ShapeShiftShaver (0.1.22): connections made, failed, lost, for the
   profiles' network events; NULL (BasiliskII) = none */
extern void (*slirp_event_hook)(const char *fmt, ...);
/* ShapeShiftShaver (0.1.59): a connection made (err 0) or refused at once
   (err = errno), address in network order, port in host order (0.1.60:
   the machines Mac OS reached, tested before the next start); NULL = none */
extern void (*slirp_lan_hook)(unsigned int addr, unsigned short port, int err);
/* 1: redirected ports take connections from anywhere, not only the local
   network (setting "redirfromanywhere", 0.1.54) */
extern int slirp_redir_anywhere;
/* Pings through ICMP sockets (0.1.38): sent, answered, unanswered, imitated
   the old way (UDP to port 7); kind 0 none yet, 1 datagram socket, 2 raw/BSD */
void slirp_tcp_stats(unsigned *rexmt_timeouts, unsigned *resent, unsigned *dup_in, unsigned *given_up);
void slirp_ping_stats(unsigned *sent, unsigned *answered, unsigned *expired,
		      unsigned *imitated, unsigned *kind);

/* you must provide the following functions: */
int slirp_can_output(void);
void slirp_output(const uint8 *pkt, int pkt_len);

int slirp_redir(int is_udp, int host_port, 
                struct in_addr guest_addr, int guest_port);
int slirp_add_exec(int do_pty, const char *args, int addr_low_byte, 
                   int guest_port);

extern const char *tftp_prefix;
extern char slirp_hostname[33];
/* ShapeShiftShaver r75: most bytes in flight toward the guest, 0 = no cap
   (set by Basilisk II: its 68k Open Transport loses packets in bursts) */
extern int slirp_guest_wnd_cap;

#ifdef __cplusplus
}
#endif

#endif
