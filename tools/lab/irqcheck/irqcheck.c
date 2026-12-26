/* irqcheck.c - IrqCheck: is a native program left alone by the interrupts?
 * (r82; lab only) Interrupts: Mac OS's 60 a second, plus a Time Manager task
 * every millisecond that computes with floating point. Meanwhile:
 *  1 every register, the condition bits and the 224 bytes under the stack
 *    pointer are filled, a loop runs, all is compared (regs.c);
 *  2 what a 3D game does (Unreal): faces described on the stack, clipped,
 *    turned, sorted, lit, through pointers to functions; the same work must
 *    give the same sum each time.
 *  3 the 32 vector registers, while the task changes them (vecs.c).
 * IrqCheck.txt: rounds, errors, the first ones. "done" at the end. The name
 * of the program ends in a digit: minutes to run (2 without). */
#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Fonts.h>
#include <Timer.h>
#include <OSUtils.h>
#include <MixedMode.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

extern void regs_loop(unsigned long loops, const unsigned long *in, unsigned long *out);
extern void vecs_loop(unsigned long loops, const unsigned long *in, unsigned long *out);
extern void vec_dirt(void);
extern unsigned long faces(unsigned long seed, int n);		/* faces.c */
extern unsigned long faces_fast(unsigned long seed, int n);	/* the same, compiled as games were */

enum { WORDS = 33 + 56 + 64 };
static FILE *f;
static TMTask task;
static volatile unsigned long ticks;
static volatile float fsum = 1.5f;

static pascal void tick(TMTask *t)
{
	float a = fsum;
	int i;
	for (i = 0; i < 6; i++) a = a * 0.75f + (float)i / 3.0f;
	fsum = a;
	ticks++;
	vec_dirt();
	PrimeTime((QElemPtr)t, 1);
}

static unsigned long rnd(void)
{
	static unsigned long s = 2463534242UL;
	s ^= s << 13; s ^= s >> 17; s ^= s << 5;
	return s;
}

static const char *place(int i)
{
	static char n[24];
	if (i < 30) sprintf(n, "r%d", i ? i + 2 : 0);
	else if (i < 33) strcpy(n, i == 30 ? "cr" : i == 31 ? "xer" : "lr");
	else if (i < 89) sprintf(n, "stack-%d", 224 - 4 * (i - 33));
	else sprintf(n, "f%d.%d", (i - 89) / 2, (i - 89) & 1);
	return n;
}

int main(void)
{
	static unsigned long in[WORDS], out[WORDS];
	static unsigned long vin[128] __attribute__((aligned(16))), vout[128] __attribute__((aligned(16)));
	unsigned long r3 = 0, bad3 = 0;
	const unsigned char *name = (const unsigned char *)0x910;	/* CurApName */
	const int c = name[name[0]];
	unsigned long end, t, rounds = 0, bad = 0, shown = 0, r2 = 0, bad2 = 0, want[8][2];
	EventRecord ev;
	int i;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitCursor();
	f = fopen("IrqCheck.txt", "w");
	if (!f) return 1;
	WaitNextEvent(everyEvent, &ev, 30, 0);
	for (i = 0; i < 8; i++) {						/* once without the task: what is right */
		want[i][0] = faces(1000 + i, 60);
		want[i][1] = faces_fast(1000 + i, 60);
	}
	task.tmAddr = (void *)NewRoutineDescriptor((ProcPtr)tick, 0xB802, 1);
	InsTime((QElemPtr)&task);
	PrimeTime((QElemPtr)&task, 1);
	t = TickCount();
	end = t + 3600UL * (c >= '1' && c <= '9' ? c - '0' : 1);
	while (TickCount() < end) {
		int k;
		for (k = 0; k < 40; k++) {
			for (i = 0; i < WORDS; i++) in[i] = rnd();
			in[31] &= 0xe000007fUL;
			for (i = 89; i < WORDS; i += 2) in[i] = (in[i] & 0xbfffffffUL) | 0x30000000UL;	/* ordinary numbers */
			regs_loop(1 + (rnd() & 0x3ffff), in, out);
			rounds++;
			for (i = 0; i < WORDS; i++)
				if (in[i] != out[i]) {
					bad++;
					if (shown++ < 40) fprintf(f, "round %lu %s: %08lx became %08lx\n", rounds, place(i), in[i], out[i]);
				}
		}
		for (k = 0; k < 40; k++) {
			for (i = 0; i < 128; i++) vin[i] = rnd();
			vecs_loop(1 + (rnd() & 0x3ffff), vin, vout);
			r3++;
			for (i = 0; i < 128; i++)
				if (vin[i] != vout[i]) {
					bad3++;
					if (shown++ < 40) fprintf(f, "vectors %lu v%d.%d: %08lx became %08lx\n", r3, i >> 2, i & 3, vin[i], vout[i]);
				}
		}
		for (k = 0; k < 400; k++) {
			const int j = rnd() & 7, w = rnd() & 1;
			const unsigned long got = w ? faces_fast(1000 + j, 60) : faces(1000 + j, 60);
			r2++;
			if (got != want[j][w]) {
				bad2++;
				if (shown++ < 40) fprintf(f, "faces %lu (%d, %s): %08lx, wanted %08lx\n", r2, j, w ? "fast" : "plain", got, want[j][w]);
			}
		}
		if (EventAvail(everyEvent, &ev)) WaitNextEvent(everyEvent, &ev, 0, 0);
	}
	RmvTime((QElemPtr)&task);
	fprintf(f, "%lu seconds, %lu Time Manager interrupts (sum %f)\nregisters: %lu rounds, %lu words changed\nfaces: %lu rounds, %lu wrong\nvectors: %lu rounds, %lu words changed\ndone\n",
			(TickCount() - t) / 60, ticks, (double)fsum, rounds, bad, r2, bad2, r3, bad3);
	fclose(f);
	SysBeep(1);
	return 0;
}
