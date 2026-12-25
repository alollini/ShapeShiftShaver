/* webcheck.c - WebCheck: Gestalt 'SSSh', pages of the web fetched by the host
 * (r80; lab only), called as Plume calls it. server.py runs on the host; its
 * addresses stand in the file "Server.txt" next to the program: http://a.b.c.d:port
 * and https://a.b.c.d:port, one a line (not 127.x: refused, it is the host).
 * WebCheck.txt says what each call answered. Right: see the end of each line
 * (Wine says -12 for the certificate, Windows and the others -13). In this lab
 * the address must be in no_proxy, else its proxy answers for https. */
#include <Quickdraw.h>
#include <Events.h>
#include <Fonts.h>
#include <Gestalt.h>
#include <MacMemory.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Menus.h>
#include <OSUtils.h>
#include <stdio.h>
#include <string.h>

typedef long (*SSSh)(long op, long a, long b, long c, long d);
enum { VERSION, OUVRE, ETAT, ENTETES, LIT, FERME, MESSAGE, ATTEND };
static SSSh w;
static FILE *f;
static char buf[32768], head[4096], text[200], http[80], https[80], url[300];

static long go(const char *what, const char *request, const char *headers, const char *body, long n, long *sum)
{
	long id, s[4] = { 0, 0, 0, 0 }, r, k, i, got = 0, rests = 0;
	const long t0 = TickCount();
	id = w(OUVRE, (long)request, (long)headers, (long)body, n);
	if (id <= 0) { fprintf(f, "%s: refused at once, %ld\r", what, id); return id; }
	*sum = 0;
	do {
		r = w(ETAT, id, (long)s, 0, 0);
		while ((k = w(LIT, id, (long)buf, sizeof(buf), 0)) > 0) {
			for (i = 0; i < k; i++) *sum = *sum * 31 + (unsigned char)buf[i];
			got += k;
		}
		if (r == 0) { w(ATTEND, 0, 0, 0, 0); rests++; }
	} while (r == 0 && TickCount() - t0 < 3600);
	k = w(ENTETES, id, (long)head, sizeof(head) - 1, 0);
	head[k > 0 ? k : 0] = 0;
	text[0] = 0;
	w(MESSAGE, id, (long)text, sizeof(text), 0);
	fprintf(f, "%s: end %ld, HTTP %ld, %ld bytes of %ld announced, headers %ld, %ld ticks, %ld rests; \"%s\"\r", what, r, s[0], got, s[2], k, TickCount() - t0, rests, text);
	fflush(f);
	if ((k = w(FERME, id, 0, 0, 0)) != 0) fprintf(f, "   FERME: %ld\r", k);
	return r;
}

int main(void)
{
	long v = 0, sum, i, k, s[4], id[9];
	char *big;
	FILE *h;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(nil); InitCursor();
	f = fopen("WebCheck.txt", "w");
	if (Gestalt('SSSh', &v) != noErr) { fprintf(f, "no SSSh\r"); fclose(f); return 1; }
	w = (SSSh)v;
	h = fopen("Server.txt", "r");
	if (!h || fscanf(h, "%79s %79s", http, https) != 2) { fprintf(f, "no Server.txt\r"); fclose(f); return 1; }
	fclose(h);
	k = w(VERSION, 0, 0, 0, 0);
	i = w(MESSAGE, 0, (long)text, sizeof(text), 0);
	fprintf(f, "version %ld, by \"%s\" (%ld)\r", k, text, i);
	sprintf(url, "GET %s/hello", http);
	go("hello", url, "User-Agent: WebCheck/1\r\nAccept: */*\r\n", 0, 0, &sum);
	fprintf(f, "   \"%.40s\"\r", buf);
	sprintf(url, "GET %s/big", http);				/* X-Sum: what the server makes of the same bytes */
	go("big", url, 0, 0, 0, &sum);
	{ const char *x = strstr(head, "X-Sum: "); unsigned long y = 0; if (x) sscanf(x + 7, "%lx", &y); fprintf(f, "   sum %08lx, the server's %08lx: %s\r", sum, y, (unsigned long)sum == y ? "same" : "DIFFERENT"); }
	big = NewPtr(300000);
	for (i = 0, k = 0; big && i < 300000; i++) { big[i] = (char)(i * 7 + (i >> 8)); k = k * 31 + (unsigned char)big[i]; }
	sprintf(url, "POST %s/echo", http);
	go("post 300000", url, "Content-Type: application/octet-stream\r\nX-Api-Key: not-a-real-one\r\n", big, 300000, &sum);
	fprintf(f, "   server: \"%.40s\", sent: \"300000 %08lx\"\r", buf, k);
	sprintf(url, "GET %s/hello", https);
	go("https, a certificate nobody signed (-13)", url, 0, 0, 0, &sum);
	sprintf(url, "GET %s/cut", http);
	go("cut in the middle (-15)", url, 0, 0, 0, &sum);
	go("a true site", "GET https://api.github.com/zen", "User-Agent: WebCheck/1\r\n", 0, 0, &sum);
	go("no such name (-10)", "GET http://no-such-name.invalid/", 0, 0, 0, &sum);
	fprintf(f, "refused: localhost %ld, ftp %ld, bad header %ld (all -4)\r", w(OUVRE, (long)"GET http://localhost/", 0, 0, 0),
		w(OUVRE, (long)"GET ftp://a.b/", 0, 0, 0), w(OUVRE, (long)url, (long)"no colon\r\n", 0, 0));
	fprintf(f, "wrong addresses: request %ld, body %ld, ROM %ld (all -3); no such number %ld, no such call %ld (-1)\r", w(OUVRE, 0xf0000000, 0, 0, 0),
		w(OUVRE, (long)"POST http://192.0.2.9/", 0, 0x0ffffff0, 0x100000), w(MESSAGE, 0, 0x40800000, 100, 0), w(ETAT, 12345, (long)s, 0, 0), w(99, 0, 0, 0, 0));
	sprintf(url, "GET %s/slow", http);
	for (i = 0; i < 9; i++) id[i] = w(OUVRE, (long)url, 0, 0, 0);
	fprintf(f, "nine at once: %ld %ld ... %ld, the ninth %ld (-6)", id[0], id[1], id[7], id[8]);
	for (i = 0, k = 0; i < 8; i++) k += w(FERME, id[i], 0, 0, 0);
	fprintf(f, "; closed: %ld; again: %ld (-1)\r", k, w(FERME, id[0], 0, 0, 0));
	fclose(f);
	return 0;
}
