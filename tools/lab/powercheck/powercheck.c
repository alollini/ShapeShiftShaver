/* powercheck.c - PowerCheck (lab program, Mac OS 9, PowerPC; r91): what the Power
 * Manager says of this Mac and of its battery: PowerCheck.txt, next to it. With a
 * battery given by the lab (SSS_BATTERY): powr 11, one battery, flags 80 on it or
 * e0 on the mains, level 0 to 255; without: powr 10, none. (The two calls give no
 * error code: what stands there is the answer itself, or nothing.) */
#include <Quickdraw.h>
#include <Windows.h>
#include <Fonts.h>
#include <Dialogs.h>
#include <Events.h>
#include <Gestalt.h>
#include <Traps.h>
#include <stdio.h>

/* PowerMgrLib (Power.h is not in Retro68) */
extern pascal short PMSelectorCount(void);
extern pascal unsigned long PMFeatures(void);
extern pascal short BatteryCount(void);
extern pascal OSErr GetScaledBatteryInfo(short n, unsigned char *info);		/* flags, warning level, reserved, level */
extern pascal OSErr GetBatteryTimes(short n, unsigned long *times);			/* now, least, most, until charged */
extern pascal unsigned char GetSleepTimeout(void), GetHardDiskTimeout(void), GetDimmingTimeout(void);
extern pascal Boolean IsSpindownDisabled(void), HardDiskPowered(void), IsProcessorCyclingEnabled(void), IsAutoSlpControlDisabled(void), IsDimmingControlDisabled(void);
extern pascal short MaximumProcessorSpeed(void), CurrentProcessorSpeed(void);

static FILE *f;
static void trap(unsigned short t, const char *what)
{
	long a = (long)NGetTrapAddress(t, 0), u = (long)NGetTrapAddress(0xA89F, 1);
	fprintf(f, "%s %04x: at %08lx%s, begins %08lx %08lx\r", what, t, a, a == u ? " (unimplemented)" : "", ((long *)a)[0], ((long *)a)[1]);
}
int main(void)
{
	long g; short n, i; OSErr e;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(NULL); InitCursor();
	f = fopen("PowerCheck.txt", "w"); if (!f) return 1;
	e = Gestalt('powr', &g); fprintf(f, "Gestalt powr: error %d, value %08lx\r", e, e ? 0 : g);
	trap(0xA09E, "dispatch"); trap(0xA09F, "scaled battery"); trap(0xA085, "PMgrOp"); trap(0xA085 | 0x400, "IdleUpdate"); trap(0xA08A, "Sleep");
	fprintf(f, "PowerMgrLib here: %d\r", (void *)PMSelectorCount != NULL); fflush(f);
	if ((void *)PMSelectorCount == NULL || (long)NGetTrapAddress(0xA09E, 0) == (long)NGetTrapAddress(0xA89F, 1)) { fprintf(f, "END\r"); fclose(f); return 0; }
	fprintf(f, "selectors %d", n = PMSelectorCount()); fflush(f);
	if (n > 0) {
		fprintf(f, ", features %08lx\r", PMFeatures()); fflush(f);
		fprintf(f, "timeouts: sleep %d, disk %d, dimming %d; spin down disabled %d, disk powered %d\r", GetSleepTimeout(), GetHardDiskTimeout(), n >= 29 ? GetDimmingTimeout() : -1, IsSpindownDisabled(), HardDiskPowered()); fflush(f);
		fprintf(f, "processor: at most %d MHz, now %d MHz, cycling %d\r", MaximumProcessorSpeed(), CurrentProcessorSpeed(), IsProcessorCyclingEnabled()); fflush(f);
		fprintf(f, "batteries %d\r", n = BatteryCount()); fflush(f);
		for (i = 0; i <= n; i++) {
			unsigned char b[4] = { 0xee, 0xee, 0xee, 0xee }; unsigned long t[4] = { 0, 0, 0, 0 };
			OSErr e1 = GetScaledBatteryInfo(i, b), e2 = i ? GetBatteryTimes(i, t) : 0;
			fprintf(f, "battery %d: error %d, flags %02x warning %d reserved %d level %d; times: error %d, %lu %lu %lu %lu s\r", i, e1, b[0], b[1], b[2], b[3], e2, t[0], t[1], t[2], t[3]); fflush(f);
		}
	}
	fprintf(f, "END\r"); fclose(f);
	return 0;
}
