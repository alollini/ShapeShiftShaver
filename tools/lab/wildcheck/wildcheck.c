/* wildcheck.c - WildCheck: what an address where nothing is does to
 * ShapeShiftShaver (lab only, r77). Every kind of PowerPC access, at three
 * wild addresses. A real Mac stops the program at the first; SSS (setting
 * ignoresegv) skips the access and lives on. Writes WildCheck.txt on the
 * Unix volume, one line before and one after each: the last line must be
 * "alive"; an "about to" without its "ok" names what ended the emulator. */
#include <MacTypes.h>
#include <Files.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Processes.h>
#include <stdio.h>
#include <string.h>

static short vref; static long dir; static short out;
static void line(const char *s) { long n = strlen(s); FSWrite(out, &n, s); n = 1; FSWrite(out, &n, "\r"); FlushVol(NULL, vref); }

#define DO(text, code, ...) do { char b[200]; line("  about to: " text); { __VA_ARGS__ } sprintf(b, "ok " text); line(b); } while (0)

int main(void)
{
	InitGraf(&qd.thePort);
	HParamBlockRec p; Str31 nm; int i;
	vref = 0; dir = 2;
	for (i = 1; ; i++) {
		memset(&p, 0, sizeof(p)); p.volumeParam.ioNamePtr = nm; p.volumeParam.ioVolIndex = i;
		if (PBHGetVInfoSync(&p) != noErr) break;
		if (p.volumeParam.ioVFSID != 0) { vref = p.volumeParam.ioVRefNum; break; }
	}
	HDelete(vref, dir, "\pWildCheck.txt");
	if (HCreate(vref, dir, "\pWildCheck.txt", 'ttxt', 'TEXT') != noErr || HOpen(vref, dir, "\pWildCheck.txt", fsRdWrPerm, &out) != noErr) return 1;
	static const unsigned long where[3] = { 0x4e560000, 0x7ffffff0, 0xfffc0010 };
	for (i = 0; i < 3; i++) {
		register unsigned long w = where[i]; char t[60];
		register unsigned long r = 0x1234; double f = 1.5;
		sprintf(t, "address %08lx", w); line(t);
		DO("lbz", 0, asm volatile("lbz %0,0(%1)" : "=r"(r) : "b"(w)););
		DO("lhz lha", 0, asm volatile("lhz %0,0(%1)\n\tlha %0,2(%1)" : "=r"(r) : "b"(w)););
		DO("lwz lwzu", 0, register unsigned long x = w; asm volatile("lwz %0,0(%1)\n\tlwzu %0,4(%1)" : "=r"(r), "+b"(x)););
		DO("lhbrx lwbrx", 0, asm volatile("lhbrx %0,0,%1\n\tlwbrx %0,0,%1" : "=r"(r) : "r"(w)););
		DO("stb sth stw", 0, asm volatile("stb %0,0(%1)\n\tsth %0,0(%1)\n\tstw %0,0(%1)" : : "r"(r), "b"(w)););
		DO("sthbrx stwbrx", 0, asm volatile("sthbrx %0,0,%1\n\tstwbrx %0,0,%1" : : "r"(r), "r"(w)););
		DO("lmw stmw", 0, asm volatile("mr 12,%0\n\tstmw 29,-12(1)\n\tlmw 29,0(12)\n\tstmw 29,0(12)\n\tlmw 29,-12(1)" : : "r"(w) : "12", "memory"););
		DO("lswi stswi", 0, asm volatile("mr 12,%0\n\tlswi 9,12,11\n\tstswi 9,12,11" : : "r"(w) : "9", "10", "11", "12"););
		DO("lwarx stwcx.", 0, asm volatile("lwarx %0,0,%1\n\tstwcx. %0,0,%1" : "=&r"(r) : "r"(w) : "cr0"););
		DO("lfs lfd", 0, asm volatile("lfs %0,0(%1)\n\tlfd %0,8(%1)" : "=f"(f) : "b"(w)););
		DO("stfs stfd stfiwx", 0, asm volatile("stfs %0,0(%1)\n\tstfd %0,8(%1)\n\tstfiwx %0,0,%1" : : "f"(f), "b"(w)););
		DO("dcbz", 0, asm volatile("dcbz 0,%0" : : "r"(w)););
		DO("dcbf icbi", 0, asm volatile("dcbf 0,%0\n\ticbi 0,%0" : : "r"(w)););
		DO("lvx", 0, asm volatile("lvx 0,0,%0" : : "r"(w)););
		DO("stvx", 0, asm volatile("stvx 0,0,%0" : : "r"(w)););
		DO("lvebx lvehx lvewx", 0, asm volatile("lvebx 1,0,%0\n\tlvehx 1,0,%0\n\tlvewx 1,0,%0" : : "r"(w)););
		DO("stvebx stvehx stvewx", 0, asm volatile("stvebx 1,0,%0\n\tstvehx 1,0,%0\n\tstvewx 1,0,%0" : : "r"(w)););
	}
	line("alive");
	FSClose(out);
	return 0;
}
