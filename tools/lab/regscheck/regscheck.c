/* regscheck.c - RegsCheck: do the registers of 68k code survive a call to
 * native code that makes ShapeShiftShaver run 68k code of its own? (r80; lab
 * only) A 68k routine (made here) fills D3-D7, A2-A4 and A6, calls a native
 * routine through Mixed Mode, compares them. The native routine calls Gestalt
 * 'SSSw': DEBUT puts Mac OS's pointer away and back (HideCursor, ShowCursor:
 * 68k traps). RegsCheck.txt: the registers lost, one bit each (3-7 = D3-D7,
 * 10-12, 14 = A2-A4, A6); 0 everywhere is right. Until r79: 1cf8 (D3 to D7,
 * A2 to A4), and the 68k code went on with somebody else's registers. */
#include <Quickdraw.h>
#include <Events.h>
#include <Fonts.h>
#include <Gestalt.h>
#include <MacMemory.h>
#include <MixedMode.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Menus.h>
#include <OSUtils.h>
#include <stdio.h>

typedef long (*SSSw)(long op, long a, long b, long c, long d);
static SSSw w;
static int what;
static Rect r = { 100, 100, 200, 300 };

static void native(void)					/* called by the 68k routine */
{
	if (what == 0) w(4, 0, 0, 0, 0);		/* FIN: no 68k code inside */
	if (what >= 1) w(1, 1, (long)&r, 0, 0);	/* DEBUT */
	if (what >= 2) w(3, 0, 0, 1, (long)&r);	/* COPIE */
	if (what >= 1) w(4, 0, 0, 0, 0);
}

static unsigned short code[100];
static int n;
static void w16(unsigned v) { code[n++] = (unsigned short)v; }
static void w32(unsigned long v) { w16((unsigned)(v >> 16)); w16((unsigned)(v & 0xffff)); }

int main(void)
{
	static const struct { unsigned short load, cmp; short bit; } R[] = {
		{ 0x263c, 0x0c83, 3 }, { 0x283c, 0x0c84, 4 }, { 0x2a3c, 0x0c85, 5 }, { 0x2c3c, 0x0c86, 6 }, { 0x2e3c, 0x0c87, 7 },
		{ 0x247c, 0xb5fc, 10 }, { 0x267c, 0xb7fc, 11 }, { 0x287c, 0xb9fc, 12 }, { 0x2c7c, 0xbdfc, 14 } };
	static const char *const N[] = { "FIN alone", "DEBUT, FIN", "DEBUT, COPIE, FIN" };
	UniversalProcPtr upp;
	FILE *f;
	long v = 0;
	int i, k;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(nil); InitCursor();
	f = fopen("RegsCheck.txt", "w");
	if (Gestalt('SSSw', &v) != noErr) { fprintf(f, "no SSSw\r"); fclose(f); return 1; }
	w = (SSSw)v;
	upp = NewRoutineDescriptor((ProcPtr)native, kCStackBased, kPowerPCISA);
	w16(0x48e7); w16(0x3f3e);				/* movem.l d2-d7/a2-a6,-(sp) */
	for (i = 0; i < 9; i++) { w16(R[i].load); w32(0x5a5a0000UL + R[i].bit); }
	w16(0x207c); w32((unsigned long)upp);	/* movea.l #upp,a0 */
	w16(0x4e90);							/* jsr (a0) */
	w16(0x7000);							/* moveq #0,d0 */
	for (i = 0; i < 9; i++) {
		w16(R[i].cmp); w32(0x5a5a0000UL + R[i].bit);
		w16(0x6704);						/* beq.s past the next one */
		w16(0x08c0); w16((unsigned)R[i].bit);	/* bset #bit,d0 */
	}
	w16(0x4cdf); w16(0x7cfc);				/* movem.l (sp)+,d2-d7/a2-a6 */
	w16(0x4e75);
	BlockMove(code, code, sizeof(code));	/* (it tells the 68k emulator: new code there) */
	for (what = 0; what < 3; what++)
		for (k = 0; k < 3; k++) {
			const long lost = CallUniversalProc((UniversalProcPtr)code, 0x31);	/* C, a long back */
			fprintf(f, "%s: registers lost %04lx\r", N[what], lost);
			fflush(f);
		}
	fclose(f);
	return 0;
}
