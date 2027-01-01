/* closer.c - lab: a desktop that keeps Super+W and closes the window in front, as Q4OS Trinity's
   does with a Mac's keys (r93). cc closer.c -o closer -lX11 ; closer "part of the title" [ms before the request] */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static Window find(Display *d, Window w, const char *t)
{
	char *n = NULL; Window r, p, *c = NULL, f = 0; unsigned k, i;
	XWindowAttributes v;		// the one that is seen: SDL may have a hidden second one
	if (XGetWindowAttributes(d, w, &v) && v.map_state == IsViewable && XFetchName(d, w, &n) && n) { if (strstr(n, t)) f = w; XFree(n); }
	if (!f && XQueryTree(d, w, &r, &p, &c, &k)) { for (i = 0; i < k && !f; i++) f = find(d, c[i], t); if (c) XFree(c); }
	return f;
}
int main(int n, char **a)
{
	Display *d = XOpenDisplay(NULL); XEvent e; Window r;
	if (!d || n < 2) return 1;
	r = DefaultRootWindow(d);
	XGrabKey(d, XKeysymToKeycode(d, XK_w), Mod4Mask, r, False, GrabModeAsync, GrabModeAsync);
	XGrabKey(d, XKeysymToKeycode(d, XK_w), Mod4Mask | Mod1Mask, r, False, GrabModeAsync, GrabModeAsync);
	XGrabKey(d, XKeysymToKeycode(d, XK_q), Mod4Mask, r, False, GrabModeAsync, GrabModeAsync);
	for (;;) {
		XNextEvent(d, &e);
		if (e.type != KeyPress) continue;
		usleep(n > 2 ? atoi(a[2]) * 1000 : 0);
		Window w = find(d, r, a[1]); XEvent c;
		memset(&c, 0, sizeof c); c.xclient.type = ClientMessage; c.xclient.window = w; c.xclient.format = 32;
		c.xclient.message_type = XInternAtom(d, "WM_PROTOCOLS", False);
		c.xclient.data.l[0] = XInternAtom(d, "WM_DELETE_WINDOW", False); c.xclient.data.l[1] = CurrentTime;
		XSendEvent(d, w, False, 0, &c); XFlush(d); printf("close asked of %lx\n", w); fflush(stdout);
	}
}
