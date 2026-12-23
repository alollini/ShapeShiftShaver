/*
 *  netcheck.h - the network tested before Mac OS starts
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  Part of Basilisk II / SheepShaver (C) 1997-2008 Christian Bauer et al.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

/*
 *  0.1.60, asked by Alex (14 Dec): before Mac OS starts, test what Mac OS
 *  will need from the network (all of it, not only the Internet), make
 *  macOS ask for its "Local Network" permission, offer Retry and Continue,
 *  and a yes given to macOS must work in the same session.
 *
 *  Tested together, 3 s at most (a few milliseconds when all is well):
 *  - macOS 15 and later: the Local Network permission. A UDP socket
 *    connected to an address of the local network sends nothing; it is
 *    refused at once (EHOSTUNREACH) while the permission is missing, and
 *    brings up macOS's question if it was never answered (Apple TN3179).
 *  - the machines of the local network Mac OS reached in the last 30 days
 *    (printers, file servers): remembered from slirp's connections in a
 *    small text file next to the PRAM file ("...nvram-net"), each tried
 *    with a TCP connect. A file server (AFP, port 548) must also answer
 *    DSIGetStatus, the Chooser's first question, which gives its name:
 *    Alex's G5 sometimes stays on the network while its file server is
 *    stuck (14 Dec).
 *  - the Internet: the last two Internet machines Mac OS reached.
 *  All well: no window. Otherwise a window lists each result; Retry tests
 *  again; Continue starts Mac OS with the network on, so what comes back
 *  later (a yes to macOS, a machine switched on) works at once: slirp asks
 *  the host anew at each try of Mac OS.
 *
 *  Use: the network code (ether_unix.cpp, ether_windows.cpp) includes this
 *  once plainly and once after "#define NETCHECK_IMPL", calls NetCheckNote
 *  from slirp's connection hook and NetCheckSave at exit; main includes it
 *  after SDL, calls NetCheckSetFile, then NetCheckBeforeBoot.
 */

#ifndef NETCHECK_H
#define NETCHECK_H

#include <string>

// slirp thread: a TCP connection Mac OS asked for was made (err 0) or not;
// the type of slirp_lan_hook (address in network order)
void NetCheckNote(unsigned int addr_be, unsigned short port, int err);
// Writes the remembered machines if they changed (network code, at exit)
void NetCheckSave(void);
// Their file, read now (main, before NetCheckBeforeBoot)
void NetCheckSetFile(const std::string &path);

enum {
	NETCHECK_PROBLEM = 1,		// something fails: show the results
	NETCHECK_LAN_REFUSED = 2	// macOS refuses this program the local network
};
// The tests (main thread, before Mac OS starts); report: one line each
int NetCheckRun(std::string &report);
// The user went on with these results (Continue)
void NetCheckContinued(int flags);

#ifdef SHEEPSHAVER
#define NETCHECK_APP "ShapeShiftShaver"
#else
#define NETCHECK_APP "Basilisk II"
#endif

#endif // NETCHECK_H


#if defined(NETCHECK_IMPL) && !defined(NETCHECK_IMPL_DONE)
#define NETCHECK_IMPL_DONE

#include <mutex>
#include <vector>
#include <chrono>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "prefs.h"
#include "clip_text.h"				// server names: MacRoman -> UTF-8

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET nc_sock;
static const nc_sock NC_NONE = INVALID_SOCKET;
static int nc_errno(void) { return WSAGetLastError(); }
static void nc_close(nc_sock s) { closesocket(s); }
static void nc_nonblock(nc_sock s) { u_long one = 1; ioctlsocket(s, FIONBIO, &one); }
#define NC_WAITING(e) ((e) == WSAEWOULDBLOCK || (e) == WSAEINPROGRESS)
#define NC_E_REFUSED WSAECONNREFUSED
#define NC_E_UNREACH WSAEHOSTUNREACH
#define NC_E_NONET   WSAENETUNREACH
#define NC_E_DOWN    WSAEHOSTDOWN
#define NC_E_TIMEOUT WSAETIMEDOUT
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#ifndef IFF_UP						// (Linux: <linux/if.h> may be in already)
#include <net/if.h>
#endif
#include <ifaddrs.h>
#if defined(__HAIKU__) && !defined(IFF_RUNNING)
#define IFF_RUNNING IFF_LINK
#endif
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
typedef int nc_sock;
static const nc_sock NC_NONE = -1;
static int nc_errno(void) { return errno; }
static void nc_close(nc_sock s) { close(s); }
static void nc_nonblock(nc_sock s) { const int v = fcntl(s, F_GETFL, 0); if (v >= 0) fcntl(s, F_SETFL, v | O_NONBLOCK); }
#define NC_WAITING(e) ((e) == EINPROGRESS || (e) == EWOULDBLOCK || (e) == EAGAIN)
#define NC_E_REFUSED ECONNREFUSED
#define NC_E_UNREACH EHOSTUNREACH
#define NC_E_NONET   ENETUNREACH
#define NC_E_DOWN    EHOSTDOWN
#define NC_E_TIMEOUT ETIMEDOUT
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

// A machine Mac OS reached
struct nc_peer {
	uint32 addr;				// IPv4, host order
	uint16 port;
	bool lan;					// local network (else Internet)
	long long last;				// time of the last connection Mac OS made
	std::string name;			// file server's name (UTF-8), learnt by the check
};

static std::mutex nc_mutex;
static std::vector<nc_peer> nc_peers;	// newest first
static std::string nc_path;
static bool nc_dirty;
static long long nc_asked;		// when the user went on while macOS refused the local network
static const size_t NC_MAX_LAN = 8, NC_MAX_NET = 2;
static const long long NC_KEEP = 30LL * 24 * 3600;	// a machine unused for 30 days is forgotten

static bool nc_is_lan(uint32 h)
{
	return (h >> 24) == 10 || (h >> 20) == 0xac1 || (h >> 16) == 0xc0a8 || (h >> 16) == 0xa9fe;
}

static std::string nc_ip(uint32 h)
{
	char b[20];
	snprintf(b, sizeof(b), "%u.%u.%u.%u", h >> 24, (h >> 16) & 255, (h >> 8) & 255, h & 255);
	return b;
}

static void nc_trim(void)			// newest first: keep the newest of each kind
{
	size_t lan = 0, net = 0;
	for (size_t i = 0; i < nc_peers.size(); ) {
		const bool l = nc_peers[i].lan;
		if (++(l ? lan : net) > (l ? NC_MAX_LAN : NC_MAX_NET))
			nc_peers.erase(nc_peers.begin() + i);
		else
			i++;
	}
}

// Name kept on one line: no control characters, at most 40 bytes of UTF-8
static std::string nc_clean_name(std::string s)
{
	for (size_t i = 0; i < s.size(); i++)
		if ((unsigned char)s[i] < 32 || s[i] == 127)
			s[i] = ' ';
	if (s.size() > 40) {
		size_t n = 40;
		while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80)
			n--;				// not inside a character
		s.resize(n);
	}
	while (!s.empty() && s[s.size() - 1] == ' ')
		s.resize(s.size() - 1);
	return s;
}

void NetCheckNote(unsigned int addr_be, unsigned short port, int err)
{
	if (err != 0)
		return;					// only what worked is worth testing later
	const uint32 h = ntohl(addr_be);
	const uint32 top = h >> 24;
	if (top == 0 || top == 127 || (h >> 8) == 0x0a0002 || top >= 224)
		return;					// nothing, this computer, slirp's own 10.0.2.x, multicast
	const bool lan = nc_is_lan(h);
	std::lock_guard<std::mutex> lock(nc_mutex);
	nc_peer p;
	p.addr = h;
	p.port = port;
	p.lan = lan;
	p.last = (long long)time(NULL);
	for (size_t i = 0; i < nc_peers.size(); i++)
		if (nc_peers[i].addr == h && nc_peers[i].port == port) {
			p.name = nc_peers[i].name;
			nc_peers.erase(nc_peers.begin() + i);
			break;
		}
	nc_peers.insert(nc_peers.begin(), p);
	nc_trim();
	nc_dirty = true;
}

void NetCheckSetFile(const std::string &path)
{
	std::lock_guard<std::mutex> lock(nc_mutex);
	nc_path = path;
	nc_peers.clear();
	nc_asked = 0;
	FILE *f = path.empty() ? NULL : fopen(path.c_str(), "r");
	if (!f)
		return;
	const long long now = (long long)time(NULL);
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		long long t = 0;
		if (sscanf(line, "asked %lld", &t) == 1) {
			nc_asked = t;
			continue;
		}
		char kind[8], ip[24];
		unsigned a, b, c, d, port;
		int used = 0;
		if (sscanf(line, "%7s %23s %u %lld %n", kind, ip, &port, &t, &used) < 4 || port == 0 || port > 65535
		 || sscanf(ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
			continue;
		nc_peer p;
		p.addr = (a << 24) | (b << 16) | (c << 8) | d;
		p.port = (uint16)port;
		p.lan = strcmp(kind, "lan") == 0;
		p.last = t;
		if (p.lan && now - t > NC_KEEP)
			continue;			// not used for 30 days: forgotten
		if (used > 0) {
			std::string n = line + used;
			while (!n.empty() && (n[n.size() - 1] == '\n' || n[n.size() - 1] == '\r'))
				n.resize(n.size() - 1);
			p.name = nc_clean_name(n);
		}
		size_t i = 0;			// newest first
		while (i < nc_peers.size() && nc_peers[i].last >= p.last)
			i++;
		nc_peers.insert(nc_peers.begin() + i, p);
	}
	fclose(f);
	nc_trim();
}

void NetCheckSave(void)
{
	std::lock_guard<std::mutex> lock(nc_mutex);
	if (!nc_dirty || nc_path.empty())
		return;
	FILE *f = fopen(nc_path.c_str(), "w");
	if (!f)
		return;
	fprintf(f, "# " NETCHECK_APP ": machines Mac OS reached, tested before it starts (delete to forget)\n");
	for (size_t i = 0; i < nc_peers.size(); i++) {
		const nc_peer &p = nc_peers[i];
		fprintf(f, "%s %s %u %lld%s%s\n", p.lan ? "lan" : "net", nc_ip(p.addr).c_str(), (unsigned)p.port, p.last,
		        p.name.empty() ? "" : " ", p.name.c_str());
	}
	if (nc_asked)
		fprintf(f, "asked %lld\n", nc_asked);
	fclose(f);
	nc_dirty = false;
}

// What a port is for, as the user knows it (NULL: unknown)
static const char *nc_service(uint16 port)
{
	switch (port) {
	case 548:  return "File server (AFP)";
	case 515:  return "Printer (LPR)";
	case 631:  return "Printer (IPP)";
	case 9100: return "Printer (port 9100)";
	case 139:
	case 445:  return "Windows file server (SMB)";
	case 21:   return "FTP server";
	case 80:
	case 8080: return "Web server";
	case 5900: return "Screen sharing (VNC)";
	default:   return NULL;
	}
}

// One connection being tried
enum { NC_R_OK, NC_R_REFUSED, NC_R_SILENT, NC_R_NOANSWER, NC_R_MACOS, NC_R_FAILED, NC_R_SKIPPED };
struct nc_try {
	nc_peer p;
	nc_sock s;
	int step;					// 0 connecting, 1 waiting for the AFP reply, 2 done
	int result, err;
	double limit;				// seconds after the start
	std::string got;			// AFP reply so far
};

static void nc_end(nc_try &t, int result, int err)
{
	if (t.s != NC_NONE)
		nc_close(t.s);
	t.s = NC_NONE;
	t.step = 2;
	t.result = result;
	t.err = err;
}

static void nc_failed(nc_try &t, int e, bool at_once, bool macos_lan)
{
	if (e == NC_E_REFUSED)
		nc_end(t, NC_R_REFUSED, e);
	else if (e == NC_E_UNREACH && at_once && macos_lan && t.p.lan)
		nc_end(t, NC_R_MACOS, e);	// macOS's Local Network refusal: no wait at all
	else if (e == NC_E_UNREACH || e == NC_E_NONET || e == NC_E_DOWN || e == NC_E_TIMEOUT)
		nc_end(t, NC_R_NOANSWER, e);
	else
		nc_end(t, NC_R_FAILED, e);
}

static void nc_connected(nc_try &t)
{
	if (t.p.port != 548) {
		nc_end(t, NC_R_OK, 0);
		return;
	}
	// DSIGetStatus: flags 0 (request), command 3, request 1, no data
	static const unsigned char req[16] = { 0, 3, 0, 1 };
	int flags = 0;
#ifdef MSG_NOSIGNAL
	flags = MSG_NOSIGNAL;
#endif
	if (send(t.s, (const char *)req, sizeof(req), flags) != (int)sizeof(req))
		nc_end(t, NC_R_SILENT, 0);
	else
		t.step = 1;
}

// Enough of the AFP reply: its header, and the server's name if it came
static bool nc_afp_done(nc_try &t)
{
	const unsigned char *b = (const unsigned char *)t.got.data();
	const size_t n = t.got.size();
	if (n < 16)
		return false;
	if (b[0] == 1 && b[1] == 3 && n >= 27 && n >= 27u + b[26]) {
		t.p.name = nc_clean_name(clip_mac_to_utf8(b + 27, b[26], false));	// offset 10: server name
		return true;
	}
	const uint32 len = ((uint32)b[8] << 24) | (b[9] << 16) | (b[10] << 8) | b[11];
	return b[0] != 1 || n >= 16 + (size_t)len;
}

static void nc_start(nc_try &t, bool macos_lan)
{
	t.s = socket(AF_INET, SOCK_STREAM, 0);
	if (t.s == NC_NONE) {
		nc_end(t, NC_R_FAILED, nc_errno());
		return;
	}
#ifndef _WIN32
	if (t.s >= FD_SETSIZE) {
		nc_end(t, NC_R_FAILED, EMFILE);
		return;
	}
#endif
	nc_nonblock(t.s);
#ifdef SO_NOSIGPIPE
	int one = 1;
	setsockopt(t.s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(t.p.port);
	sa.sin_addr.s_addr = htonl(t.p.addr);
	if (connect(t.s, (struct sockaddr *)&sa, sizeof(sa)) == 0)
		nc_connected(t);
	else {
		const int e = nc_errno();
		if (NC_WAITING(e))
			t.step = 0;
		else
			nc_failed(t, e, true, macos_lan);
	}
}

// All tries at once, until each is done or its time is up
static void nc_run(std::vector<nc_try> &tries, bool macos_lan)
{
	for (size_t i = 0; i < tries.size(); i++)
		nc_start(tries[i], macos_lan);
	const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	for (;;) {
		const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		fd_set rd, wr, ex;
		FD_ZERO(&rd);
		FD_ZERO(&wr);
		FD_ZERO(&ex);
		nc_sock top = 0;
		int waiting = 0;
		for (size_t i = 0; i < tries.size(); i++) {
			nc_try &t = tries[i];
			if (t.step == 2)
				continue;
			if (now >= t.limit) {
				nc_end(t, t.step == 1 ? NC_R_SILENT : NC_R_NOANSWER, 0);
				continue;
			}
			waiting++;
			if (t.step == 0) {
				FD_SET(t.s, &wr);
				FD_SET(t.s, &ex);		// Windows: a failed connect shows here
			} else
				FD_SET(t.s, &rd);
			if (t.s > top)
				top = t.s;
		}
		if (!waiting)
			break;
		struct timeval tv;
		tv.tv_sec = 0;
		tv.tv_usec = 50000;
		if (select((int)top + 1, &rd, &wr, &ex, &tv) <= 0)
			continue;
		for (size_t i = 0; i < tries.size(); i++) {
			nc_try &t = tries[i];
			if (t.step == 0 && (FD_ISSET(t.s, &wr) || FD_ISSET(t.s, &ex))) {
				int e = 0;
				socklen_t l = sizeof(e);
				getsockopt(t.s, SOL_SOCKET, SO_ERROR, (char *)&e, &l);
				if (e == 0)
					nc_connected(t);
				else
					nc_failed(t, e, false, macos_lan);
				if (!t.p.lan && t.result == NC_R_OK && t.step == 2)
					for (size_t k = 0; k < tries.size(); k++)	// one Internet answer is enough
						if (!tries[k].p.lan && tries[k].step != 2)
							nc_end(tries[k], NC_R_SKIPPED, 0);
			} else if (t.step == 1 && FD_ISSET(t.s, &rd)) {
				char buf[512];
				const int k = (int)recv(t.s, buf, sizeof(buf), 0);
				if (k > 0) {
					t.got.append(buf, k);
					if (nc_afp_done(t))
						nc_end(t, NC_R_OK, 0);
				} else			// closed: did the reply come?
					nc_end(t, t.got.size() >= 16 ? NC_R_OK : NC_R_SILENT, 0);
			}
		}
	}
}

#ifndef _WIN32
// The IPv4 networks this computer is on (Ethernet, Wi-Fi: broadcast-capable)
struct nc_if { uint32 addr, mask; };
static std::vector<nc_if> nc_interfaces(void)
{
	std::vector<nc_if> v;
	struct ifaddrs *list = NULL;
	if (getifaddrs(&list) != 0)
		return v;
	for (struct ifaddrs *i = list; i; i = i->ifa_next) {
		const unsigned want = IFF_UP | IFF_RUNNING | IFF_BROADCAST;
		if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET
		 || (i->ifa_flags & (want | IFF_LOOPBACK)) != want)
			continue;
		nc_if f;
		f.addr = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
		f.mask = ntohl(((struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr);
		if (f.addr != 0 && ~f.mask >= 3)	// room for another machine
			v.push_back(f);
	}
	freeifaddrs(list);
	return v;
}
#endif

#ifdef __APPLE__
static bool nc_macos_lan_privacy(void)	// macOS 15 and later
{
	char v[32] = "";
	size_t n = sizeof(v) - 1;
	return sysctlbyname("kern.osproductversion", v, &n, NULL, 0) == 0 && atoi(v) >= 15;
}

// 1: allowed, 0: refused or not answered yet, -1: nothing to try. A UDP
// socket connected to another address of each network: no packet is sent
static int nc_lan_permission(const std::vector<nc_if> &ifs)
{
	int r = -1;
	for (size_t k = 0; k < ifs.size() && r != 1; k++) {
		const uint32 hosts = ~ifs[k].mask, me = ifs[k].addr & hosts;
		uint32 other = me + 1;
		if (other >= hosts)
			other = me == 1 ? 2 : 1;
		struct sockaddr_in sa;
		memset(&sa, 0, sizeof(sa));
		sa.sin_family = AF_INET;
		sa.sin_port = htons(9);				// "discard", were anything sent
		sa.sin_addr.s_addr = htonl((ifs[k].addr & ifs[k].mask) | other);
		const int s = socket(AF_INET, SOCK_DGRAM, 0);
		if (s < 0)
			continue;
		if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) == 0)
			r = 1;
		else if (errno == EHOSTUNREACH)
			r = 0;
		close(s);
	}
	return r;
}
#endif

static std::string nc_err_text(int e)
{
#ifdef _WIN32
	char b[32];
	snprintf(b, sizeof(b), "error %d", e);
	return b;
#else
	return strerror(e);
#endif
}

int NetCheckRun(std::string &report)
{
	report.clear();
	const char *eth = PrefsFindString("ether");
	if (PrefsFindBool("nonet") || !eth || strcmp(eth, "slirp") != 0)
		return 0;				// not through this computer's own sockets
	std::vector<nc_peer> peers;
	long long asked;
	{
		std::lock_guard<std::mutex> lock(nc_mutex);
		peers = nc_peers;
		asked = nc_asked;
	}
#ifdef _WIN32
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
		return 0;
#endif
	int flags = 0;
	bool macos_lan = false, has_lan = false;
	for (size_t i = 0; i < peers.size(); i++)
		has_lan |= peers[i].lan;
#ifndef _WIN32
	const std::vector<nc_if> ifs = nc_interfaces();
	if (ifs.empty() && !peers.empty()) {
		report += "This computer has no network connection (no Ethernet or Wi-Fi address).\n";
		flags |= NETCHECK_PROBLEM;
	}
#endif
#ifdef __APPLE__
	if (nc_macos_lan_privacy() && !ifs.empty()) {
		macos_lan = true;
		const int p = nc_lan_permission(ifs);
		if (p == 0) {
			report += "macOS Local Network permission: refused, or not answered yet\n";
			flags |= NETCHECK_LAN_REFUSED;
			if (has_lan || !asked)	// once told, no window again until Mac OS uses the network
				flags |= NETCHECK_PROBLEM;
		} else if (p == 1) {
			report += "macOS Local Network permission: allowed\n";
			if (asked) {
				std::lock_guard<std::mutex> lock(nc_mutex);
				nc_asked = 0;
				nc_dirty = true;
			}
		}
	}
#endif
	(void)asked;				// (macOS only)
	(void)has_lan;
	// The machines: local ones 2 s (a file server 2.5 s), the Internet 3 s
	std::vector<nc_try> tries(peers.size());
	for (size_t i = 0; i < peers.size(); i++) {
		tries[i].p = peers[i];
		tries[i].s = NC_NONE;
		tries[i].step = 2;
		tries[i].result = NC_R_FAILED;
		tries[i].err = 0;
		tries[i].limit = !peers[i].lan ? 3.0 : peers[i].port == 548 ? 2.5 : 2.0;
	}
	nc_run(tries, macos_lan);
#ifdef _WIN32
	WSACleanup();
#endif
	int net_tried = 0, net_ok = 0;
	for (size_t i = 0; i < tries.size(); i++) {
		const nc_try &t = tries[i];
		if (!t.p.lan) {
			net_tried++;
			net_ok += t.result == NC_R_OK;
			continue;
		}
		const char *what = nc_service(t.p.port);
		std::string line = what ? what : "Machine";
		if (!t.p.name.empty())
			line += " \"" + t.p.name + "\"";
		line += " " + nc_ip(t.p.addr);
		if (!what) {
			char b[16];
			snprintf(b, sizeof(b), " port %u", (unsigned)t.p.port);
			line += b;
		}
		switch (t.result) {
		case NC_R_OK:
			line += ": OK";
			break;
		case NC_R_REFUSED:
			line += ": refused (the machine answers, but this service is off)";
			break;
		case NC_R_SILENT:
			line += ": connects, but the file server does not answer (stuck? restarting File Sharing, "
			        "or the machine, usually helps)";
			break;
		case NC_R_NOANSWER:
			line += ": no answer (switched off, asleep or not on this network?)";
			break;
		case NC_R_MACOS:
			line += ": refused by macOS (Local Network permission)";
			break;
		default:
			line += ": failed (" + nc_err_text(t.err) + ")";
			break;
		}
		report += line + "\n";
		if (t.result != NC_R_OK)
			flags |= NETCHECK_PROBLEM;
		if (t.result == NC_R_OK && t.p.name != peers[i].name) {
			std::lock_guard<std::mutex> lock(nc_mutex);	// a file server's name, learnt
			for (size_t k = 0; k < nc_peers.size(); k++)
				if (nc_peers[k].addr == t.p.addr && nc_peers[k].port == t.p.port) {
					nc_peers[k].name = t.p.name;
					nc_dirty = true;
				}
		}
	}
	if (net_tried) {
		if (net_ok)
			report += "Internet: OK\n";
		else {
			report += "Internet: no answer from the last sites Mac OS reached\n";
			flags |= NETCHECK_PROBLEM;
		}
	}
#ifdef SHEEPSHAVER
	// The profile's network events (ether.cpp) keep it too
	size_t a = 0;
	while (a < report.size()) {
		size_t b = report.find('\n', a);
		if (b == std::string::npos)
			b = report.size();
		ether_event("check before start: %s", report.substr(a, b - a).c_str());
		a = b + 1;
	}
#endif
	return flags;
}

void NetCheckContinued(int flags)
{
	if (flags & NETCHECK_LAN_REFUSED) {
		{
			std::lock_guard<std::mutex> lock(nc_mutex);
			nc_asked = (long long)time(NULL);
			nc_dirty = true;
		}
#ifdef NETCHECK_LAN_TOLD
		NETCHECK_LAN_TOLD();	// no second notice once Mac OS runs
#endif
	}
	NetCheckSave();
}

#endif // NETCHECK_IMPL


#if defined(SDL_MAJOR_VERSION) && !defined(NETCHECK_IMPL) && !defined(NETCHECK_DIALOG_DONE)
#define NETCHECK_DIALOG_DONE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Before Mac OS starts: the tests, and a window while something fails
static void NetCheckBeforeBoot(void)
{
	if (!PrefsFindBool("netcheck"))
		return;
	for (;;) {
		std::string report;
		const int r = NetCheckRun(report);
		if (!(r & NETCHECK_PROBLEM))
			return;
		std::string text = "Network test before Mac OS starts:\n\n" + report;
		if (r & NETCHECK_LAN_REFUSED)
			text += "\nmacOS does not (yet) let " NETCHECK_APP " use the local network, so Mac OS could not "
			        "print or reach file servers. If macOS asks \"Allow " NETCHECK_APP " to find devices on "
			        "local networks?\": Allow, then Retry. If it does not ask: Open Settings (Privacy & "
			        "Security, Local Network), turn " NETCHECK_APP " on (each line, if it is listed more than "
			        "once), then Retry.\n";
		text += "\nRetry: test again. Continue: start Mac OS now, network on: what works later (a "
		        "permission given, a machine switched on) works at once, no need to restart.";
		fprintf(stderr, "%s\n", text.c_str());
		if (getenv("SSS_NO_ALERTS")) {	// headless test runs: go on
			NetCheckContinued(r);
			return;
		}
		int hit = 0;
#if SDL_VERSION_ATLEAST(2, 0, 14) && !SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_MessageBoxButtonData b[3];
		int n = 0;
		b[n].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
		b[n].buttonid = 1;
		b[n++].text = "Retry";
#ifdef __APPLE__
		if (r & NETCHECK_LAN_REFUSED) {
			b[n].flags = 0;
			b[n].buttonid = 2;
			b[n++].text = "Open Settings";
		}
#endif
		b[n].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
		b[n].buttonid = 0;
		b[n++].text = "Continue";
		SDL_MessageBoxData box;
		memset(&box, 0, sizeof(box));
		box.flags = SDL_MESSAGEBOX_WARNING;
		box.title = NETCHECK_APP ": network";
		box.message = text.c_str();
		box.numbuttons = n;
		box.buttons = b;
		if (SDL_ShowMessageBox(&box, &hit) < 0)
			hit = 0;			// no window possible: go on (results printed above)
		if (hit == 2)
			SDL_OpenURL("x-apple.systempreferences:com.apple.preference.security?Privacy_LocalNetwork");
#endif
		if (hit == 0) {
			NetCheckContinued(r);
			return;
		}
	}
}
#endif
