/* circle.c - Circle (r81, lab only): a program that goes round in circles reading where nothing is, and never gives Mac OS its turn */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
int main(void)
{
	EventRecord ev; volatile long *p = (volatile long *)0xfffffffc; long n = 0;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitCursor();
	WaitNextEvent(everyEvent, &ev, 60, 0);
	for (;;) n += *p + p[-1 - (n & 1)];
}
