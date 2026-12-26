/* circle.c - Circle (r81, lab only): a program that goes round in circles reading
 * where nothing is, and never gives Mac OS its turn. Under a name that ends in
 * "j": it jumps where nothing is instead (01758000 with memory from 10000000,
 * 90000000 on any) */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
int main(void)
{
	EventRecord ev; volatile long *p = (volatile long *)0xfffffffc; long n = 0;
	const unsigned char *name = (const unsigned char *)0x910;		/* CurApName */
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitCursor();
	WaitNextEvent(everyEvent, &ev, 60, 0);
	if (name[name[0]] == 'j') {
		static unsigned long nowhere[2];
		nowhere[0] = *(volatile unsigned long *)0x10c >= 0x10000000 ? 0x01758000 : 0x90000000;	/* BufPtr */
		((void (*)(void))nowhere)();
	}
	for (;;) n += *p + p[-1 - (n & 1)];
}
