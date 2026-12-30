/*
 *  sheepshaver_glue.cpp - Glue Kheperix CPU to SheepShaver CPU engine interface
 *
 *  SheepShaver (C) 1997-2008 Christian Bauer and Marc Hellwig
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
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "rsrc_patches.h"
#include "main.h"
#include "prefs.h"
#include "xpram.h"
#include "xlowmem.h"
#include "emul_op.h"
#include "rom_patches.h"
#include "macos_util.h"
#include "block-alloc.hpp"
#include "sigsegv.h"
#include "cpu/ppc/ppc-cpu.hpp"
#include "cpu/ppc/ppc-operations.hpp"
#include "jit-abi.hpp"
void ppc_fp_settle_fpscr(uint32 &f);	// ppc-execute.cpp (A5)
void ppc_fp_restore_fpscr(uint32 &fpscr, uint32 saved);
void ppc_fp_host_env_check(void);		// host FPU settings, repaired after host code
static void video_vbl_checked(void);
extern uint32 ppc_fp_env_repairs, ppc_fp_env_bad[2];
#include "cpu/ppc/ppc-instructions.hpp"
#include "thunks.h"

// Used for NativeOp trampolines
#include "video.h"
#include "name_registry.h"
#include "serial.h"
#include "ether.h"
#include "timer.h"
#include "sys.h"				// media_events_get (0.1.51)
#include "../hote_web/hote_web.h"	// Gestalt 'SSSh' (r80)
#if SSS_COMMON_ENGINE
#include "vm_alloc.h"
#include "../engine/engine_regs.hpp"	// the translator shared with Ptolemy-Ports (r80)
static bool engine_on = false;			// setting commonengine, and it could start
#endif

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <sys/stat.h>
#include <dirent.h>
#include "sss_version.h"
#include "host_desc.h"			// this computer in one line (shared with Basilisk II, r80)
#ifdef __linux__
#include "host_keyboard.h"		// an Apple keyboard? (profile, r91)
#endif
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#ifndef W_OK
#define W_OK 2
#endif
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#endif
#else
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/utsname.h>
#include <dlfcn.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
extern uint32 ppc_illegal_count, ppc_illegal_last_pc, ppc_illegal_last_op;	// ppc-execute.cpp
extern uint32 ppc_trap_count;
extern void (*ppc_illegal_hook)(uint32 pc, uint32 opcode, int kind);
static volatile uint32 prof_fault_count, prof_fault_pc, prof_fault_addr;	// faults skipped (ignoresegv)
static volatile double prof_t_now;					// profiler time (s), for the fault list
// 0.1.25: macOS Settings window open (prefs_macosx.mm): it is modal on the
// emulator's thread, so Mac OS waits meanwhile; profiles count that time as
// idle and say how long, ticks are not counted as lost
volatile bool prof_settings_open;
// 0.1.47: one of ShapeShiftShaver's message boxes open (a crash notice, the
// freeze question...): Mac OS waits for its button the same way. The first
// few are listed in the profile with how long they stayed open
volatile bool prof_box_open;
static double prof_box_paused_s, prof_box_from;
static uint32 prof_box_n;
static struct { double t, secs; char text[72]; } prof_boxes[6];

void prof_box_begin(const char *text)
{
	prof_box_from = prof_t_now;
	if (prof_box_n < sizeof(prof_boxes) / sizeof(prof_boxes[0])) {
		char *o = prof_boxes[prof_box_n].text;
		size_t i = 0;
		for (; text && text[i] && text[i] != '\n' && i < sizeof(prof_boxes[0].text) - 4; i++)
			o[i] = text[i];
		if (text && text[i] && text[i] != '\n')
			o[i++] = '.', o[i++] = '.', o[i++] = '.';
		o[i] = 0;
		prof_boxes[prof_box_n].t = prof_t_now;
		prof_boxes[prof_box_n].secs = -1;		// still open
	}
	prof_box_open = true;
}

void prof_box_end(void)
{
	prof_box_open = false;
	HostPauseEnded();
	if (prof_box_n < sizeof(prof_boxes) / sizeof(prof_boxes[0]))
		prof_boxes[prof_box_n].secs = prof_t_now - prof_box_from;
	prof_box_n++;
}
#if defined(__APPLE__) && defined(__x86_64__) || defined(SSS_NOZERO)
extern volatile uint32_t sigsegv_lowmem_emulated;	// sigsegv.cpp: low memory or kernel data reached by a fault
#endif
extern uint32 ppc_jit_exact_mem_lo, ppc_jit_exact_mem_hi;	// ppc-translate.cpp (0.1.38)

// 0.1.22: where programs crashed (illegal instruction, failed trap check,
// SheepShaver instruction outside its places), first 6 places; and a notice
// to the user, once per session, at the next interrupt (a safe moment)
enum { ILL_ILLEGAL, ILL_TRAP, ILL_STRAY, ILL_FAULT, ILL_JUMP };
struct prof_ill_t { uint32 pc, op, lr, n; int kind; double t0, t1; char app[32]; };
static prof_ill_t prof_ills[6];
static uint32 prof_stray_count;						// SheepShaver instructions outside their places
static uint32 prof_jump_count;						// jumps where no memory is (0.1.24)
extern uint32 ppc_code_base[8], ppc_code_size[8];	// ppc-cpu.cpp: where code may run
extern int ppc_code_ranges;
extern bool (*ppc_new_block_hook)(uint32 pc);
extern bool ppc_check_new_block(uint32 pc);
extern uint32 ppc_last_block_pc;
static volatile int crash_notice;					// 1 = to show, 2 = shown
static volatile int crash_notice_kind;
static volatile uint32 crash_notice_pc, crash_notice_addr;
extern uint32 RaveFrames(void);		// rave/rave_host.cpp: pictures drawn by our 3D engine
extern uint32 RaveLevels(void);		// their mean levels, 0 to 255, added up (r84)

namespace {										// defined with the profiler, below
static void prof_note_illegal(uint32 pc, uint32 op, int kind);
static void crash_notice_show(void);
static uint32 callback_skip_count, callback_skip_from, callback_skip_to;	// r72: see crash_stop
static uint32 crash_stop_count, crash_stop_pc;		// r69: programs stopped as on a real Mac
static uint64 crash_stop_last_us;
static bool crash_stop_wild;						// r81: asked for by wild_run or stray_jump_hook, not by illegal instructions
static uint32 wild_run;								// r81: wild memory accesses in a row, and since when
static uint64 wild_run_us;
}
// 0.1.29: interrupts and Mac OS's kernel. M4, 8 Dec: Mac OS froze with its
// window (beach ball) until a force quit; one profile caught the kernel's
// SystemCrash. Its cause, read right in 0.1.35 (Elliot Nunn's annotated
// NanoKernel, Exceptions.s): kernel flags bit 0x00800000 is GlobalFlagSystem,
// "the System (68k emulator) context is running", not "an interrupt is
// pending"; handing an interrupt to the kernel (RunSystemContext) while it is
// set stops Mac OS ("System Context already running!").
// 0.1.35: why the record goes wrong (M4, 9 Dec, Photoshop filter, frozen):
// interrupt() runs the kernel in a nested CPU loop and, when that loop
// returns, puts back the interrupted pc/lr/ctr/r1 whatever the kernel did.
// Correct only if the kernel resumes the trampolines last in, first out; an
// interrupt handed over from inside another one's processing (the 68k
// emulator runs native routines then) breaks that order. RandoOnSteam's
// macemu fork (osxguestnewglenginehack, GPL) found the same: native-mode
// delivery is valid only from the outermost loop. Now: only at exec_depth 0;
// one arriving deeper waits and is raised again when the loops unwind.
extern uint32 SystemCrashPC;						// rom_patches.cpp (0 = not patched)
static int exec_depth;								// CPU loops inside the main one (calls, interrupts)
static volatile int irq_kernel_depth;				// interrupts being delivered through the kernel now
static volatile uint32 irq_kernel_count;			// delivered through the kernel
static volatile uint32 irq_cur_pc, irq_cur_lr, irq_cur_68k;	// what the latest one interrupted
static volatile double irq_cur_t;
static volatile uint32 irq_held_count;				// held back: the emulator context ran in native mode
static volatile uint32 irq_nested_count;			// waited: arrived inside a nested CPU loop (0.1.35)
static bool irq_nested_wait;						// one is waiting for the loops to unwind
static double irq_held_t0, irq_held_t1, irq_held_run_t, irq_held_run_max;
static uint32 irq_held_pc, irq_held_lr, irq_held_68k, irq_held_flags;	// the first one
// The kernel's record of which context runs vs ShapeShiftShaver's run mode,
// checked at interrupts in the outermost loop (0.1.35, read only): the first
// mismatch of each kind, for the profile. 0: run mode native but the
// emulator context runs (the held case); 1: run mode 68k but a native context
// runs; 2: the kernel's current context and its own flag disagree
struct kbook_t { uint32 n, pc, lr, r24, mode, flags, enables, cp, scp, cp_pc, cp_lr, scp_pc; double t; };
static kbook_t kbook[3];
static void kbook_check(const powerpc_registers *r);
// The last interrupt decisions (HandleInterrupt), and a copy of them taken at
// the first "kernel record wrong": which path came just before (0.1.35)
enum { IRQ_68K, IRQ_NATIVE, IRQ_NESTED, IRQ_HELD, IRQ_IN_KERNEL, IRQ_EMUL_OP, IRQ_EMUL_OP_MASKED };
struct irq_log_t { double t; uint32 pc, r24, flags; uint8 what, mode, depth, sys; };
static irq_log_t irq_log[32], kbook_log[16];
static uint32 irq_log_i;
static int kbook_log_n;
static void irq_log_note(const powerpc_registers *r, int what)
{
	irq_log_t &e = irq_log[irq_log_i++ & 31];
	e.t = prof_t_now;
	e.pc = r->pc;
	e.r24 = r->gpr[24];
	e.flags = ReadMacInt32(KERNEL_DATA_BASE + 0x660);
	e.what = what;
	e.mode = ReadMacInt32(XLM_RUN_MODE);
	e.depth = exec_depth > 255 ? 255 : exec_depth;
	e.sys = ReadMacInt32(KERNEL_DATA_BASE + 0x65c) == ReadMacInt32(KERNEL_DATA_BASE + 0x658);
}
// 0.1.35: the return point each nested CPU loop expects (its trampoline; for
// execute_68k the 68k emulator's dispatch entry of M68K_EXEC_RETURN, at the
// opcode table + 0xfe41 x 8). A PowerPC EXEC_RETURN through
// another one = the kernel resumed interrupted code out of order (the hazard
// above): counted for the profile, read only
static uint32 xret_expect[32];
static uint32 xret_count, xret_hit, xret_want, xret_depth, xret_owner, xret_mode;
static double xret_t;
// 0.1.41: the last CPU loop events, for a main loop that ended by itself
// (M4 10 Dec, Photoshop: a return instruction at depth 1, then the
// outermost loop returned with none of its own). what: I interrupt, 6
// execute_68k, M Mac OS routine, P PowerPC routine (enter: a = entry, b =
// return point), R return instruction (a = pc, b = expected), L left (depth
// after), T outermost loop returned (a = pc)
struct loop_ev_t { double t; uint32 a, b, r1; char what; uint8 depth, mode; };
static loop_ev_t loop_log[32];
static uint32 loop_log_n;
static inline void loop_note(char what, uint32 a, uint32 b, uint32 r1)
{
	loop_ev_t &e = loop_log[loop_log_n++ & 31];
	e.t = prof_t_now;
	e.what = what;
	e.a = a;
	e.b = b;
	e.r1 = r1;
	e.depth = exec_depth < 0 ? 0 : exec_depth > 255 ? 255 : exec_depth;
	e.mode = (uint8)ReadMacInt32(XLM_RUN_MODE);
}
static double xret_enter_t[32];			// when each open loop started, by whom, where
static char xret_enter_kind[32];
static uint32 xret_enter_entry[32];
static double xret_last_enter_t;			// the loop the last return instruction ended
static char xret_last_enter_kind;
static uint32 xret_last_enter_entry;
static inline void exec_depth_enter(uint32 ret, char what, uint32 entry, uint32 r1)
{
	loop_note(what, entry, ret, r1);
	if (exec_depth >= 0 && exec_depth < 32) {
		xret_expect[exec_depth] = ret;
		xret_enter_t[exec_depth] = prof_t_now;
		xret_enter_kind[exec_depth] = what;
		xret_enter_entry[exec_depth] = entry;
	}
	exec_depth++;
}
static inline void exec_depth_leave(powerpc_cpu *cpu)
{
	--exec_depth;
	loop_note('L', 0, 0, 0);
	if (exec_depth == 0 && irq_nested_wait) {	// a native-mode interrupt waited: raise it again
		irq_nested_wait = false;
		cpu->trigger_interrupt();
#if SSS_COMMON_ENGINE
		if (engine_on)
			ce_irq();
#endif
	}
}
// How Mac OS stopped, if it did: 1 = its kernel's SystemCrash, 2 = it ran
// into ShapeShiftShaver's return instruction outside a call (the main loop
// then returned: "quit by itself", M4 8 Dec)
struct mac_stop_t {
	int kind;
	double t, irq_t;
	uint32 pc, lr, ctr, cr, r1, r6, r7, r24, mode, nest, kflags, kmask, depth, kdepth;
	uint32 irq_pc, irq_lr, irq_68k;
	uint32 at, code[16];							// 64 bytes of code from "at"
};
static mac_stop_t mac_stop;
// 0.1.32: Mac OS stopped answering (no clock tick for 10 s while it runs):
// ShapeShiftShaver asked what to do (freeze_check); the profile says so
static uint32 freeze_asked, freeze_answer;			// times asked; last answer: 0 wait, 1 quit, 2 restart
static double freeze_asked_t;						// the first time (profile clock)
static uint32 emul_op_prev_mode;					// run mode before the current EMUL_OP
static bool mac_readable(uint32 addr);
static void exec_return_check(uint32 pc);
static void irq_note_held(const powerpc_registers *r, uint32 kflags);

// 0.1.37: Mac OS's kernel switching from its native context to itself (M4
// freezes, 9 Dec: Acrobat, DragThing, Photoshop). Its record of the running
// context (KD+0x65c ContextPtr vs 0x658 SysContextPtr) said native while
// the 68k emulator ran; the emulator's next Mixed Mode call (KCall 1) then
// saved the emulator into the native context block and "switched" to it:
// a loop through ROM+312b00-312e00 for ever. How it got there: 68k code run
// by ShapeShiftShaver inside native code (0.1.36 left the run mode at
// EMUL_OP after Execute68k from a native routine, so the next clock tick
// ran the 68k interrupt routine, VBL tasks and the mouse included, inside
// native code). The lab makes it in a second the same way.
// Guards (execute_68k, HandleInterrupt, FindLibSymbol, the KCall stub) and
// what each saw, for the profile:
static const uint32 KCB_SIZE = 0x300;			// a context block (regs, FPRs; the two are 0x300 apart)
static inline bool kernel_native_current(void)	// the kernel's record: native code runs
{
	const uint32 cp = ReadMacInt32(KERNEL_DATA_BASE + 0x65c), scp = ReadMacInt32(KERNEL_DATA_BASE + 0x658);
	return cp && scp && cp != scp;
}
// The 68k emulator runs while the record says native code does: the record
// is wrong. Set it to the emulator's context as a switch to it would
static void kernel_record_to_system(void)
{
	const uint32 kd = KERNEL_DATA_BASE, scp = ReadMacInt32(kd + 0x658);
	WriteMacInt32(kd + 0x65c, scp);
	WriteMacInt32(kd + 0x660, (ReadMacInt32(kd + 0x660) & 0xff7f0000) | 0x00800000 | (ReadMacInt32(scp) & 0x0000ffff));
	WriteMacInt32(kd + 0x664, ReadMacInt32(scp + 4));
}
static uint32 recfix_count; static double recfix_t; static uint32 recfix_pc, recfix_mode;
static void recfix_note(uint32 pc, uint32 mode)		// at a clock tick (HandleInterrupt)
{
	if (!recfix_count++) { recfix_t = prof_t_now; recfix_pc = pc; recfix_mode = mode; }
}
static uint32 x68n_count, x68n_op, x68n_entry, x68n_mode;	// 68k code run by us, native code current
static double x68n_t;
static uint32 kself_count, kself_r24, kself_lr, kself_flags, kself_mode;	// KCall 1 to the current context
static double kself_t;
static uint32 xret_last_pc, xret_last_depth;	// last return instruction (profile of a lost main loop)
static double xret_last_t;

// 0.1.18: the first 4 places (pc) that faulted, how often, when, last address.
// r80: the program too, and at the first fault the registers and the code
// (Speedometer on the M4, a web page on the Mac Pro: the pc alone said nothing)
struct prof_fault_t { uint32 pc, addr, n; double t0, t1; uint32 first, lr, g[32], code[16]; char app[32]; uintptr host; };
static prof_fault_t prof_faults[4];
static void cur_app_name(char *out);
// 0.1.25: registers at the first fault inside the 68k DR emulator's own code
// (its cache flush walks a table at r7, range r3-r4, branch to patch at r6)
static uint64 prof_inval_unplaced;			// r75: invalidations past the ring (not in the page list)
static volatile uint32 prof_dr_regs[9];			// pc lr r3 r4 r5 r6 r7 r31, [8] = set
// r74: how often the DR starts its cache of translated code again, and why.
// Seen from the clock tick: its write pointer (control word b20) went back
// to the start (b08). Near the end before = the cache was full; else the DR
// dropped it on its own (Mac OS told it that 68k code changed). After each
// one all 68k code is translated again: the cost of the DR in real work
static uint32 dr_refill_full, dr_refill_early, dr_fill_last, dr_fill_early_sum;
static inline void dr_refill_watch(void)
{
	const uint32 ed = KernelDataAddr + 0x1000;			// EmulatorData
	const uint32 start = ReadMacInt32(ed + 0xb08), fill = ReadMacInt32(ed + 0xb20) - start;
	const uint32 room = ReadMacInt32(ed + 0xb0c) - start;	// b0c: where the DR says "full"
	if (start - DR_CACHE_BASE >= DR_CACHE_SIZE || fill > room)
		return;											// not set up yet
	if (fill < dr_fill_last) {
		if (dr_fill_last >= room - room / 8)
			dr_refill_full++;
		else {
			dr_refill_early++;
			dr_fill_early_sum += dr_fill_last >> 10;
		}
	}
	dr_fill_last = fill;
}
// r77: 68k code that uses a wild pointer: its registers and the top of its
// stack at the first such access, and at each illegal instruction. The return
// addresses there name the program and the way it came, which the place alone
// does not (Mac Pro, 21 Dec; the lab under Wine, 22 Dec)
struct regs68_t { uint32 pc, d[8], a[8], st[24]; };
static regs68_t prof_first68;						// pc 0 = none
static void regs68_note(regs68_t &e, uint32 pc, const uint32 *g)	// g: the 32 PowerPC registers
{
	for (int i = 0; i < 8; i++)
		e.d[i] = g[8 + i];
	for (int i = 0; i < 7; i++)
		e.a[i] = g[16 + i];
	const uint32 sp = e.a[7] = g[1];
	for (int i = 0; i < 24; i++)
		e.st[i] = !(sp & 1) && sp - RAMBase < RAMSize - 96 ? ReadMacInt32(sp + 4 * i) : 0;
	e.pc = pc;
}
static bool in_68k_emulator(uint32 pc)				// Mac OS's (interpreter in ROM), the DR's, its translations
{
	return pc - (ROMBase + 0x360000) < 0x1a0000
		|| (DREmulatorReady && (pc - DR_EMULATOR_BASE < DR_EMULATOR_SIZE || pc - DR_CACHE_BASE < DR_CACHE_SIZE));
}
static void regs68_print(FILE *f, const regs68_t &e)
{
	fprintf(f, "      d0-d7 %08x %08x %08x %08x %08x %08x %08x %08x\n", e.d[0], e.d[1], e.d[2], e.d[3],
			e.d[4], e.d[5], e.d[6], e.d[7]);
	fprintf(f, "      a0-a7 %08x %08x %08x %08x %08x %08x %08x %08x\n", e.a[0], e.a[1], e.a[2], e.a[3],
			e.a[4], e.a[5], e.a[6], e.a[7]);
	fprintf(f, "      stack from a7:");
	for (int i = 0; i < 24; i++)
		fprintf(f, "%s %08x", i == 8 || i == 16 ? "\n                    " : "", e.st[i]);
	fprintf(f, "\n");
}

// Whose code made an access (r80): the Mac's, translated; ours (copies, drawing
// and some instructions done for the Mac); or a library's. A fault in one of
// these passed for the Finder's (SDL's mouse capture on Haiku, 25 Dec)
static const char *prof_host_place(uintptr p, char *out, size_t n)
{
#if PPC_ENABLE_JIT
	extern uintptr kpx_jit_code_lo, kpx_jit_code_hi;
	if (p - kpx_jit_code_lo < kpx_jit_code_hi - kpx_jit_code_lo)
		return "Mac code (translated)";
#endif
	const char *file = "?", *name = "";
	uintptr from = 0;
#ifdef _WIN32
	char path[MAX_PATH] = "";
	HMODULE m = NULL;
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &m)
		&& GetModuleFileNameA(m, path, sizeof(path) - 1)) {
		file = path;
		from = (uintptr)m;
	}
#else
	Dl_info di;
	memset(&di, 0, sizeof(di));
	if (dladdr((void *)p, &di) && di.dli_fname) {
		file = di.dli_fname;
		name = di.dli_sname ? di.dli_sname : "";
		from = di.dli_sname ? (uintptr)di.dli_saddr : (uintptr)di.dli_fbase;
	}
#endif
	for (const char *c = file; *c; c++)
		if ((*c == '/' || *c == '\\') && c[1])
			file = c + 1;
	snprintf(out, n, "this computer's code, %.60s %.60s+%#llx", file, name, (unsigned long long)(p - from));
	return out;
}

static void prof_note_fault(uint32 pc, uint32 addr, const uint32 *g, uint32 lr, uintptr host)	// fault handler: no locks, no calls
{
	prof_fault_count++;
	prof_fault_pc = pc;
	prof_fault_addr = addr;
	// below RAMSize the address is RAM on a real Mac (RAM from 0): a fault
	// of ours when RAM starts elsewhere here, not a sign of a crash
	if (!crash_notice && addr >= RAMSize) {
		crash_notice_kind = ILL_FAULT;
		crash_notice_pc = pc;
		crash_notice_addr = addr;
		crash_notice = 1;
	}
	for (int i = 0; i < 4; i++) {
		prof_fault_t &e = prof_faults[i];
		if (e.n && e.pc != pc)
			continue;
		if (!e.n) {
			e.pc = pc;
			e.t0 = prof_t_now;
			e.first = addr;
			e.host = host;
			e.lr = lr;
			for (int j = 0; j < 32; j++)
				e.g[j] = g[j];
			for (uint32 j = 0; j < 16; j++)
				e.code[j] = pc - RAMBase < RAMSize - 64 || pc - ROMBase < ROM_AREA_SIZE - 64 ? ReadMacInt32(pc + 4 * j) : 0;
			cur_app_name(e.app);
		}
		e.n++;
		e.addr = addr;
		e.t1 = prof_t_now;
		return;
	}
}
// 0.1.32: 68k crash notes. Mac OS's 68k emulator met an illegal or an F-line
// instruction (Mac OS then says "an error of type 3" or "10"): which one,
// where, in which program, with the 68k registers (rom_patches.cpp hooks
// the two places; the exception itself goes on unchanged). First 6 places,
// a place seen again only counts. M4, 8 Dec: a game quit with both errors
// and the profile could not say where.
extern uint32 ExcNotePlaces;						// rom_patches.cpp: places hooked
extern uint32 DRCodeMapTop;							// rom_patches.cpp (r74)
extern bool QuickStartPatched;						// rom_patches.cpp: USB start-up wait taken out
struct exc68_t {
	double t0, t1;
	uint32 vec, pc, n, sr;
	uint32 w[4];									// 8 words from the instruction on
	regs68_t r;
	char app[32];									// the current application (CurApName)
};
static exc68_t exc68[6];
static volatile uint32 exc68_used;					// entries filled (the profile reads up to it)
static volatile uint32 exc68_count[2];				// illegal, F-line

// The current application's name (CurApName, a Pascal string of 31
// characters at most); "(none)" before Mac OS set it (the boot)
static void cur_app_name(char *out)
{
	const uint32 len = ReadMacInt8(0x910);
	if (!len || len > 31) {
		strcpy(out, "(none)");
		return;
	}
	for (uint32 i = 0; i < len; i++) {
		const uint8 ch = ReadMacInt8(0x911 + i);
		out[i] = ch >= 0x20 && ch < 0x7f ? ch : '?';
	}
	out[len] = 0;
}

// The emulator's registers at the hook: d0-d7 = r8-r15, a0-a6 = r16-r22, a7 =
// r1, r24 = 2 past the instruction, r25 = the high byte of the SR
static void exc68_note(const uint32 *g)
{
	const uint32 vec = g[6], pc = g[24] - 2;
	exc68_count[vec == 0x2c]++;
	uint32 used = exc68_used;
	for (uint32 i = 0; i < used; i++)
		if (exc68[i].pc == pc && exc68[i].vec == vec) {
			exc68[i].n++;
			exc68[i].t1 = prof_t_now;
			return;
		}
	if (used >= 6)
		return;
	exc68_t &e = exc68[used];
	e.t0 = e.t1 = prof_t_now;
	e.vec = vec;
	e.pc = pc;
	e.n = 1;
	e.sr = g[25];
	for (int i = 0; i < 4; i++)
		e.w[i] = (pc - RAMBase) < RAMSize - 16 || (pc - ROMBase) < ROM_AREA_SIZE - 16 ? ReadMacInt32(pc + 4 * i) : 0;
	regs68_note(e.r, pc, g);
	cur_app_name(e.app);
	__atomic_store_n(&exc68_used, used + 1, __ATOMIC_RELEASE);
}

extern volatile uint64 prof_present_us;				// video_sdl2.cpp: drawing time (profiles)
extern volatile uint32 prof_present_gaps[4], prof_vbl_gaps[4];	// video_sdl2.cpp: pacing (0.1.26)
extern volatile uint32 prof_drag_vbls, prof_drag_updates;		// video_sdl2.cpp: drags (0.1.28)
extern volatile uint32 prof_unseen_updates;					// video_sdl2.cpp: updates not drawn, window not in view (r71)
extern volatile uint32 prof_host_arrow_fixes;					// video_sdl2.cpp: macOS arrow put away (0.1.50)
extern volatile uint32 prof_ovl_gestures, prof_ovl_watchdog;	// video_sdl2.cpp: Gestalt 'SSSw' (r76)
extern uint32 prof_show_photos, prof_show_shows, prof_show_dropped, prof_show_most;	// mac_show.h: its version 2 (r80)
extern uint64 prof_show_draw_us, prof_show_draws;
extern volatile uint32 prof_top_clicks;						// video_sdl2.cpp: clicks on the first line in full screen (r78)
extern char video_top_note[];								// macOS's own window over it
extern volatile uint32 prof_kept_presses;					// presses against an edge that macOS kept (r79)
extern double prof_kept_x, prof_kept_y;
extern char video_renderer_desc[], video_scale_desc[], video_scale_full_desc[], video_scaling_setting[];
char prof_vmdir_name[256];				// the .sheepvm in use, "" = default settings (main_unix.cpp, 0.1.35)
char boot_keys_note[128];					// keys held at start, written by video_sdl2.cpp (0.1.34)
#ifndef _WIN32
#include <pthread.h>
#include <time.h>
#include <sys/resource.h>
#endif
#if defined(__HAIKU__)
#include <OS.h>
#endif
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#endif
extern uint64 ether_bytes_out, ether_bytes_in;		// ether.cpp: network traffic (profiles)
extern uint32 ether_packets_out, ether_packets_in;
extern void ether_count_sent(uint32 mp);
#ifdef HAVE_MALLOC_H
#include <malloc.h>
#endif

#ifdef USE_SDL_VIDEO
#include "my_sdl.h"
#endif

#if ENABLE_MON
#include "mon.h"
#include "mon_disass.h"
#endif

#define DEBUG 0
#include "debug.h"

// B0 profiler (0.1.5): where the CPU thread is, read by the sampler thread
enum { PROF_GUEST, PROF_HOST, PROF_IDLE };	// Mac code, SheepShaver routine, idle
enum { PROF_NATIVE_OP = 1000 };				// prof_host_op: EMUL_OP number, or this + NATIVE_OP
volatile int prof_where = PROF_GUEST;
volatile uint32 prof_host_op = 0;
static void prof_start(void);
static void prof_stop(void);
static void prof_write(void);
extern uint64 disk_bytes_read, disk_bytes_written;		// disk.cpp (profiler: MB/s)
extern uint64 usb_io_n[2], usb_io_bytes[2], usb_io_us[2], usb_io_max_us[2];	// disk.cpp: USB disk
extern char audio_host_status[];						// audio.cpp: sound at startup
extern uint32 audio_component_opens, audio_component_open_errs, audio_device_errs;
extern uint64 extfs_bytes_read, extfs_bytes_written;	// extfs.cpp

extern "C" {
#include "dis-asm.h"
}

// Emulation time statistics
#ifndef EMUL_TIME_STATS
#define EMUL_TIME_STATS 0
#endif

#if EMUL_TIME_STATS
static clock_t emul_start_time;
static uint32 interrupt_count = 0, ppc_interrupt_count = 0;
static clock_t interrupt_time = 0;
static uint32 exec68k_count = 0;
static clock_t exec68k_time = 0;
static uint32 native_exec_count = 0;
static clock_t native_exec_time = 0;
static uint32 macos_exec_count = 0;
static clock_t macos_exec_time = 0;
#endif

static void enter_mon(void)
{
	// Start up mon in real-mode
#if ENABLE_MON
	const char *arg[4] = {"mon", "-m", "-r", NULL};
	mon(3, arg);
#endif
}

// From main_*.cpp
extern uintptr SignalStackBase();

// From rsrc_patches.cpp
extern "C" void check_load_invoc(uint32 type, int16 id, uint32 h);
extern "C" void named_check_load_invoc(uint32 type, uint32 name, uint32 h);

// PowerPC EmulOp to exit from emulation loop
const uint32 POWERPC_EXEC_RETURN = POWERPC_EMUL_OP | 1;

// Enable Execute68k() safety checks?
#define SAFE_EXEC_68K 1

// Save FP state in Execute68k()?
#define SAVE_FP_EXEC_68K 1

// Interrupts in EMUL_OP mode?
#define INTERRUPTS_IN_EMUL_OP_MODE 1

// Interrupts in native mode?
#define INTERRUPTS_IN_NATIVE_MODE 1

// Pointer to Kernel Data
static KernelData * kernel_data;

// SIGSEGV handler
sigsegv_return_t sigsegv_handler(sigsegv_address_t, sigsegv_address_t);

#if PPC_ENABLE_JIT && PPC_REENTRANT_JIT
// Special trampolines for EmulOp and NativeOp
static uint8 *emul_op_trampoline;
static uint8 *native_op_trampoline;
#endif


/**
 *		PowerPC emulator glue with special 'sheep' opcodes
 **/

enum {
	PPC_I(SHEEP) = PPC_I(MAX),
	PPC_I(SHEEP_MAX)
};

class sheepshaver_cpu
	: public powerpc_cpu
{
	void init_decoder();
	void execute_sheep(uint32 opcode);

public:

	// Constructor
	sheepshaver_cpu();

	// Profiler (another thread): racy reads, fine for statistics
#if SSS_COMMON_ENGINE
	uint32 prof_pc() const		{ return engine_on && ce_busy() ? ce_now(CE_PC) : pc(); }
	uint32 prof_gpr(int i) const	{ return engine_on && ce_busy() ? ce_now(i) : gpr(i); }
	uint32 prof_lr() const		{ return engine_on && ce_busy() ? ce_now(CE_LR) : lr(); }
	uint32 prof_ctr() const		{ return engine_on && ce_busy() ? ce_now(CE_CTR) : ctr(); }
#else
	uint32 prof_pc() const		{ return pc(); }
	uint32 prof_gpr(int i) const	{ return gpr(i); }
	uint32 prof_lr() const		{ return lr(); }
	uint32 prof_ctr() const		{ return ctr(); }
#endif

	// r69: see crash_stop_hook
	bool can_crash_stop() const
	{
		const uint32 sp = gpr(1);
		return SysErrorTvect && exec_depth == 0 && ReadMacInt32(XLM_RUN_MODE) == MODE_NATIVE
			&& PrefsFindBool("crashstop")
			&& !(crash_stop_count && GetTicks_usec() - crash_stop_last_us < 2000000)	// SysError came back: no loop
			&& !(sp & 3) && sp - RAMBase < RAMSize && sp - RAMBase >= 0x3000
			&& mac_readable(ReadMacInt32(SysErrorTvect));
	}
	bool ask_crash_stop()						// at this block's end
	{
		if (!can_crash_stop())
			return false;
		crash_stop_wild = true;
		spcflags().set(SPCFLAG_CPU_CRASH_STOP);
		return true;
	}
	bool crash_stop()
	{
		const uint32 sp = gpr(1);
		const bool wild = crash_stop_wild;
		crash_stop_wild = false;
		if (!can_crash_stop())
			return false;
		// r72: a call-back whose code is gone. System code (system heap or ROM)
		// has just called a routine of another fragment through its vector
		// (r12 = the vector, ctr = its code, the caller reloads its r2 at the
		// return address) and the very first instructions there are not code:
		// the routine's fragment was unloaded and its memory used again (the
		// LaserWriter 8 LPR module leaves its Open Transport notifier behind
		// when the printer does not answer: the crash at Shut Down, manual
		// 15). No program is at fault: return to the caller as a routine that
		// did nothing. Setting callbackskip.
		const uint32 ra = lr();
		if (!wild && pc() - ctr() <= 8 && mac_readable(gpr(12)) && ReadMacInt32(gpr(12)) == ctr()
			&& mac_readable(ra) && ReadMacInt32(ra) == 0x80410014		// lwz r2,20(r1)
			&& (ra - ROMBase < ROM_SIZE || (mac_readable(ReadMacInt32(0x2a6)) && ra >= ReadMacInt32(0x2a6) && ra < ReadMacInt32(ReadMacInt32(0x2a6))))
			&& PrefsFindBool("callbackskip")) {
			if (!callback_skip_count++)
				callback_skip_from = ra;
			callback_skip_to = ctr();
			gpr(3) = 0;
			pc() = ra;
			return true;
		}
		const uint32 code = ReadMacInt32(SysErrorTvect), toc = ReadMacInt32(SysErrorTvect + 4);
		crash_stop_count++;
		crash_stop_last_us = GetTicks_usec();
		crash_stop_pc = pc();
		const uint32 nsp = (sp - 512) & ~15;	// below what the program may still use; a proper frame
		WriteMacInt32(nsp, sp);
		gpr(1) = nsp;
		gpr(2) = toc;
		gpr(3) = wild ? 2 : 3;					// dsAddressErr, what a G4 gives there, or dsIllInstErr
		lr() = pc();							// if Mac OS ever comes back: on as before
		pc() = code;
		return true;
	}

	// CR & XER accessors
	uint32 get_cr() const		{ return cr().get(); }
	void set_cr(uint32 v)		{ cr().set(v); }
	uint32 get_xer() const		{ return xer().get(); }
	void set_xer(uint32 v)		{ xer().set(v); }

	// Execute NATIVE_OP routine
	void execute_native_op(uint32 native_op);
	static void JIT_ABI call_execute_native_op(powerpc_cpu * cpu, uint32 native_op);

	// Execute EMUL_OP routine
	void execute_emul_op(uint32 emul_op);
	static void JIT_ABI call_execute_emul_op(powerpc_cpu * cpu, uint32 emul_op);

	// Execute 68k routine
	void execute_68k(uint32 entry, M68kRegisters *r);

	// Execute ppc routine
	void execute_ppc(uint32 entry);

	// Execute MacOS/PPC code
	uint32 execute_macos_code(uint32 tvect, int nargs, uint32 const *args);

#if PPC_ENABLE_JIT
	// Compile one instruction
	virtual int compile1(codegen_context_t & cg_context);
#endif
	// Resource manager thunk
	void get_resource(uint32 old_get_resource);
	static void JIT_ABI call_get_resource(powerpc_cpu * cpu, uint32 old_get_resource);

	// Handle MacOS interrupt
	void interrupt(uint32 entry);

#if SSS_COMMON_ENGINE
	// The common engine (r80): the registers go to it and come back; between
	// the two, all that is ours sees them where they always were
	void execute(uint32 entry);
	void engine_give(void);
	void engine_take(void);
	void engine_take_fp(void);
	void engine_sheep(uint32 opcode, uint32 at);
	void engine_irq(void);
	void engine_other(uint32 at);
	void engine_after(void);
#endif

	// Make sure the SIGSEGV handler can access CPU registers
	friend sigsegv_return_t sigsegv_handler(sigsegv_info_t *sip);
	friend void sigsegv_fatal(sigsegv_info_t *sip);
};

// What runs the Mac's PowerPC code, for the profile and Gestalt 'SSSi'
static const char *engine_name(bool jit)
{
#if SSS_COMMON_ENGINE
	if (engine_on)
		return "JIT common";
#endif
	return jit ? "JIT" : "interpreter";
}

// Intel code on Apple silicon (Rosetta)? Then generated code costs more.
#if defined(__APPLE__) && defined(__x86_64__)
#include <sys/sysctl.h>
static bool running_under_rosetta(void)
{
	int r = 0;
	size_t n = sizeof(r);
	return sysctlbyname("sysctl.proc_translated", &r, &n, NULL, 0) == 0 && r == 1;
}
#else
static bool running_under_rosetta(void) { return false; }
#endif

sheepshaver_cpu::sheepshaver_cpu()
{
	init_decoder();
#if SSS_COMMON_ENGINE
	engine_on = vm_mirror && ce_init((uint8 *)vm_mirror, PrefsFindBool("profile"));
	// r84: the page its exceptions come to: a program's lost write there, which
	// harms nothing with our own engine, must not wipe it out
	if (engine_on)
		vm_protect((void *)(vm_mirror + 0xfff00000), 0x10000, VM_PAGE_READ);
#endif

#if PPC_ENABLE_JIT
	if (PrefsFindBool("jit")
#if SSS_COMMON_ENGINE
		&& !engine_on
#endif
		) {
		extern bool ppc_jit_fast_fpu;			// ppc-translate.cpp
		ppc_jit_fast_fpu = PrefsFindBool("jitfastfpu");
		// Tiered JIT: runs in the interpreter before a block is compiled.
		// 0 = automatic: 50 (compiling costs ~30 runs), 500 under Rosetta
		// (it translates the generated Intel code once more, at run time)
		extern int ppc_jit_threshold;			// ppc-cpu.cpp
		int t = PrefsFindInt32("jitthreshold");
		if (t <= 0)
			t = running_under_rosetta() ? 500 : 50;
		ppc_jit_threshold = t;
		enable_jit();
	}
#endif
}

void sheepshaver_cpu::init_decoder()
{
	static const instr_info_t sheep_ii_table[] = {
		{ "sheep",
		  (execute_pmf)&sheepshaver_cpu::execute_sheep,
		  PPC_I(SHEEP),
		  D_form, 6, 0, CFLOW_JUMP | CFLOW_TRAP
		}
	};

	const int ii_count = sizeof(sheep_ii_table)/sizeof(sheep_ii_table[0]);
	D(bug("SheepShaver extra decode table has %d entries\n", ii_count));

	for (int i = 0; i < ii_count; i++) {
		const instr_info_t * ii = &sheep_ii_table[i];
		init_decoder_entry(ii);
	}
}

/*		NativeOp instruction format:
		+------------+-------------------------+--+-----------+------------+
		|      6     |                         |FN|    OP     |      2     |
		+------------+-------------------------+--+-----------+------------+
		 0         5 |6                      18 19 20      25 26        31
*/

typedef bit_field< 19, 19 > FN_field;
typedef bit_field< 20, 25 > NATIVE_OP_field;
typedef bit_field< 26, 31 > EMUL_OP_field;
// selector + 3 in the low 6 bits: OP_SYSTEM_CRASH (60 since 0.1.56) is the last that fits
static_assert(OP_MAX + 3 <= 64, "EMUL_OP selectors: no room left in the PowerPC opcode");

JIT_ABI void sheepshaver_cpu::call_execute_emul_op(powerpc_cpu * cpu, uint32 emul_op) {
	static_cast<sheepshaver_cpu *>(cpu)->execute_emul_op(emul_op);
}

// Execute EMUL_OP routine
void sheepshaver_cpu::execute_emul_op(uint32 emul_op)
{
	M68kRegisters r68;
	WriteMacInt32(XLM_68K_R25, gpr(25));
	emul_op_prev_mode = ReadMacInt32(XLM_RUN_MODE);	// for MacOSKernelCrash (0.1.29)
	WriteMacInt32(XLM_RUN_MODE, MODE_EMUL_OP);
	for (int i = 0; i < 8; i++)
		r68.d[i] = gpr(8 + i);
	for (int i = 0; i < 7; i++)
		r68.a[i] = gpr(16 + i);
	r68.a[7] = gpr(1);
	uint32 saved_cr = get_cr() & 0xff9fffff; // mask_operand::compute(11, 8)
	uint32 saved_xer = get_xer();
	const int prof_saved = prof_where;		// profiler: host routine
	prof_where = PROF_HOST;
	prof_host_op = emul_op;
	EmulOp(&r68, gpr(24), emul_op);
	prof_where = prof_saved;
	set_cr(saved_cr);
	set_xer(saved_xer);
	for (int i = 0; i < 8; i++)
		gpr(8 + i) = r68.d[i];
	for (int i = 0; i < 7; i++)
		gpr(16 + i) = r68.a[i];
	gpr(1) = r68.a[7];
	WriteMacInt32(XLM_RUN_MODE, MODE_68K);
}

// SheepShaver's own instructions (primary opcode 6, illegal on a G4) count
// only where SheepShaver put them (0.1.22): the ROM area (68k emulator
// table, patches), its own memory (native routine thunks), the DR
// emulator's areas. Elsewhere such a word is data run as code by a program
// gone wild: it could quit or restart ShapeShiftShaver, or run a disk
// routine with garbage registers; now it is illegal there, as on a G4.
static inline bool sheep_op_place_ok(uint32 pc)
{
	return pc - ROMBase < ROM_AREA_SIZE || SheepMem::Contains(pc)
		|| (DREmulatorReady && (pc - DR_EMULATOR_BASE < DR_EMULATOR_SIZE || pc - DR_CACHE_BASE < DR_CACHE_SIZE));
}

// PowerOff() (patched to EMUL_RETURN): Mac OS has shut down
static void emul_return_quit(void)
{
	SetQuitReason("Mac OS shut down (Shut Down, or the Power key)", QUIT_SHUT_DOWN);
	VideoKeepSize();
	QuitEmulator();
}

#if PPC_ENABLE_JIT
// Called from compiled code: System V functions on 64-bit Windows too, as
// the precompiled x86-64 operations call them (JIT_ABI, 0.1.64). Each takes
// and returns full 32-bit values (a bool in r3 came back with garbage in
// the upper bits of eax before)
static void JIT_ABI jit_emul_return_quit(void) { emul_return_quit(); }
static void JIT_ABI jit_exec_return_check(uint32 pc);
static void JIT_ABI jit_check_load_invoc(uint32 type, uint32 id, uint32 h) { check_load_invoc(type, (int16)id, h); }
static void JIT_ABI jit_named_check_load_invoc(uint32 type, uint32 name, uint32 h) { named_check_load_invoc(type, name, h); }
static uint32 JIT_ABI jit_NQD_sync_hook(uint32 p) { return NQD_sync_hook(p) ? 1 : 0; }
static uint32 JIT_ABI jit_NQD_bitblt_hook(uint32 p) { return NQD_bitblt_hook(p) ? 1 : 0; }
static uint32 JIT_ABI jit_NQD_fillrect_hook(uint32 p) { return NQD_fillrect_hook(p) ? 1 : 0; }
static uint32 JIT_ABI jit_NQD_unknown_hook(uint32 p) { return NQD_unknown_hook(p) ? 1 : 0; }
static void JIT_ABI jit_NQD_bitblt(uint32 p) { NQD_bitblt(p); }
static void JIT_ABI jit_NQD_invrect(uint32 p) { NQD_invrect(p); }
static void JIT_ABI jit_NQD_fillrect(uint32 p) { NQD_fillrect(p); }
#endif


// Execute SheepShaver instruction
void sheepshaver_cpu::execute_sheep(uint32 opcode)
{
//	D(bug("Extended opcode %08x at %08x (68k pc %08x)\n", opcode, pc(), gpr(24)));
	assert(((opcode >> 26) & 0x3f) == 6);

	if (!sheep_op_place_ok(pc())) {
		prof_stray_count++;
		prof_note_illegal(pc(), opcode, ILL_STRAY);
		if (!PrefsFindBool("ignoreillegal")) {	// stops, as any illegal instruction
			fprintf(stderr, "Illegal instruction (ShapeShiftShaver's, outside its places) at %08x, opcode = %08x\n",
					pc(), opcode);
			abort();
		}
		pc() += 4;
		return;
	}

	switch (opcode & 0x3f) {
	case 0:		// EMUL_RETURN
		emul_return_quit();
		break;

	case 1:		// EXEC_RETURN
		exec_return_check(pc());
		spcflags().set(SPCFLAG_CPU_EXEC_RETURN);
		break;

	case 2:		// EXEC_NATIVE
		execute_native_op(NATIVE_OP_field::extract(opcode));
		if (FN_field::test(opcode))
			pc() = lr();
		else
			pc() += 4;
		break;

	default:	// EMUL_OP
		execute_emul_op(EMUL_OP_field::extract(opcode) - 3);
		pc() += 4;
		break;
	}
}

#if SSS_COMMON_ENGINE
/*
 *  The common engine (setting commonengine; engine/common_engine.h). Nested
 *  runs work as with our own loop: a run starts with our registers and leaves
 *  them there, whatever ran in between on the engine's.
 */
static bool engine_fp_here;				// the floating-point and vector registers are with us

void sheepshaver_cpu::engine_give(void)
{
	engine_regs_give(loop_regs());
	if (engine_fp_here) {
		engine_fp_here = false;
		engine_fp_give(loop_regs());
	}
}

void sheepshaver_cpu::engine_take(void)
{
	engine_regs_take(loop_regs());
}

// Most of our routines need none of these: taken by those that do
void sheepshaver_cpu::engine_take_fp(void)
{
	if (engine_on && !engine_fp_here) {
		engine_fp_take(loop_regs());
		engine_fp_here = true;
	}
}

void sheepshaver_cpu::execute(uint32 entry)
{
	if (!engine_on) {
		powerpc_cpu::execute(entry);
		return;
	}
	pc() = entry;
	engine_give();
	ce_run();
	engine_take();
}

// Interrupts, returns: what our own loop looks at after each block
void sheepshaver_cpu::engine_after(void)
{
	bool go = true;
	if (!spcflags().empty()) {
		engine_take_fp();
		do
			go = loop_check();
		while (go && !spcflags().empty());
	}
	engine_give();
	if (!go)
		ce_stop();
	if (!spcflags().empty())
		ce_irq();
}

void sheepshaver_cpu::engine_sheep(uint32 opcode, uint32 at)
{
	engine_take();
	pc() = at;
	execute_sheep(opcode);
	engine_after();
}

void sheepshaver_cpu::engine_irq(void)
{
	engine_take();
	engine_after();
}

void sheepshaver_cpu::engine_other(uint32 at)
{
	engine_take();
	engine_take_fp();
	pc() = at;
	if (!ppc_check_new_block(at))			// a jump into nothing (r81: sigsegv_handler)
		interpret_one();
	engine_after();
}

#endif

// Compile one instruction
#if PPC_ENABLE_JIT
int sheepshaver_cpu::compile1(codegen_context_t & cg_context)
{
#if defined(__aarch64__)
	// arm64 JIT (PocketShaver's ops): SHEEP opcodes go through the generic
	// call to execute_sheep; the code below needs ops it does not have
	return COMPILE_FAILURE;
#endif
	const instr_info_t *ii = cg_context.instr_info;
	if (ii->mnemo != PPC_I(SHEEP))
		return COMPILE_FAILURE;
	if (!sheep_op_place_ok(cg_context.pc))		// a call to execute_sheep says so
		return COMPILE_FAILURE;

	int status = COMPILE_FAILURE;
	powerpc_dyngen & dg = cg_context.codegen;
	uint32 opcode = cg_context.opcode;

	switch (opcode & 0x3f) {
	case 0:		// EMUL_RETURN
		dg.gen_invoke(jit_emul_return_quit);
		status = COMPILE_CODE_OK;
		break;

	case 1:		// EXEC_RETURN
		dg.gen_invoke_im(jit_exec_return_check, cg_context.pc);	// outside any call / out of order (0.1.29, 0.1.35)
		dg.gen_spcflags_set(SPCFLAG_CPU_EXEC_RETURN);
		// Don't check for pending interrupts, we do know we have to
		// get out of this block ASAP
		dg.gen_exec_return();
		status = COMPILE_EPILOGUE_OK;
		break;

	case 2: {	// EXEC_NATIVE
		uint32 selector = NATIVE_OP_field::extract(opcode);
		switch (selector) {
#if !PPC_REENTRANT_JIT
		// Filter out functions that may invoke Execute68k() or
		// CallMacOS(), this would break reentrancy as they could
		// invalidate the translation cache and even overwrite
		// continuation code when we are done with them.
		case NATIVE_PATCH_NAME_REGISTRY:
			dg.gen_invoke(DoPatchNameRegistry);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_VIDEO_INSTALL_ACCEL:
			dg.gen_invoke(VideoInstallAccel);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_VIDEO_VBL:
			dg.gen_invoke(video_vbl_checked);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_GET_RESOURCE:
		case NATIVE_GET_1_RESOURCE:
		case NATIVE_GET_IND_RESOURCE:
		case NATIVE_GET_1_IND_RESOURCE:
		case NATIVE_R_GET_RESOURCE: {
			static const uint32 get_resource_ptr[] = {
				XLM_GET_RESOURCE,
				XLM_GET_1_RESOURCE,
				XLM_GET_IND_RESOURCE,
				XLM_GET_1_IND_RESOURCE,
				XLM_R_GET_RESOURCE
			};
			uint32 old_get_resource = ReadMacInt32(get_resource_ptr[selector - NATIVE_GET_RESOURCE]);
			typedef void (JIT_ABI *func_t)(dyngen_cpu_base, uint32);
			func_t func = &sheepshaver_cpu::call_get_resource;
			dg.gen_invoke_CPU_im(func, old_get_resource);
			status = COMPILE_CODE_OK;
			break;
		}
#endif
		case NATIVE_CHECK_LOAD_INVOC:
			dg.gen_load_T0_GPR(3);
			dg.gen_load_T1_GPR(4);
			dg.gen_se_16_32_T1();
			dg.gen_load_T2_GPR(5);
			dg.gen_invoke_T0_T1_T2(jit_check_load_invoc);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NAMED_CHECK_LOAD_INVOC:
			dg.gen_load_T0_GPR(3);
			dg.gen_load_T1_GPR(4);
			dg.gen_load_T2_GPR(5);
			dg.gen_invoke_T0_T1_T2(jit_named_check_load_invoc);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_SYNC_HOOK:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0_ret_T0(jit_NQD_sync_hook);
			dg.gen_store_T0_GPR(3);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_BITBLT_HOOK:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0_ret_T0(jit_NQD_bitblt_hook);
			dg.gen_store_T0_GPR(3);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_FILLRECT_HOOK:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0_ret_T0(jit_NQD_fillrect_hook);
			dg.gen_store_T0_GPR(3);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_UNKNOWN_HOOK:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0_ret_T0(jit_NQD_unknown_hook);
			dg.gen_store_T0_GPR(3);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_BITBLT:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0(jit_NQD_bitblt);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_INVRECT:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0(jit_NQD_invrect);
			status = COMPILE_CODE_OK;
			break;
		case NATIVE_NQD_FILLRECT:
			dg.gen_load_T0_GPR(3);
			dg.gen_invoke_T0(jit_NQD_fillrect);
			status = COMPILE_CODE_OK;
			break;
		}
		// Could we fully translate this NativeOp?
		if (status == COMPILE_CODE_OK) {
			if (!FN_field::test(opcode))
				cg_context.done_compile = false;
			else {
				dg.gen_load_T0_LR_aligned();
				dg.gen_set_PC_T0();
				cg_context.done_compile = true;
			}
			break;
		}
#if PPC_REENTRANT_JIT
		// Try to execute NativeOp trampoline
		if (!FN_field::test(opcode))
			dg.gen_set_PC_im(cg_context.pc + 4);
		else {
			dg.gen_load_T0_LR_aligned();
			dg.gen_set_PC_T0();
		}
		dg.gen_mov_32_T0_im(selector);
		dg.gen_jmp(native_op_trampoline);
		cg_context.done_compile = true;
		status = COMPILE_EPILOGUE_OK;
		break;
#else
		// Invoke NativeOp handler
		if (!FN_field::test(opcode)) {
			typedef void (JIT_ABI *func_t)(dyngen_cpu_base, uint32);
			func_t func = &sheepshaver_cpu::call_execute_native_op;
			dg.gen_invoke_CPU_im(func, selector);
			cg_context.done_compile = false;
			status = COMPILE_CODE_OK;
		}
		// Otherwise, let it generate a call to execute_sheep() which
		// will cause necessary updates to the program counter
		break;
#endif
	}

	default: {	// EMUL_OP
		uint32 emul_op = EMUL_OP_field::extract(opcode) - 3;
#if PPC_REENTRANT_JIT
		// Try to execute EmulOp trampoline
		dg.gen_set_PC_im(cg_context.pc + 4);
		dg.gen_mov_32_T0_im(emul_op);
		dg.gen_jmp(emul_op_trampoline);
		cg_context.done_compile = true;
		status = COMPILE_EPILOGUE_OK;
		break;
#else
		// Invoke EmulOp handler
		typedef void (JIT_ABI *func_t)(dyngen_cpu_base, uint32);
		func_t func = &sheepshaver_cpu::call_execute_emul_op;
		dg.gen_invoke_CPU_im(func, emul_op);
		cg_context.done_compile = false;
		status = COMPILE_CODE_OK;
		break;
#endif
	}
	}
	return status;
}
#endif

// Screen refresh: SDL and the OpenGL driver draw from the emulator's thread,
// then the host FPU settings are checked (ppc-execute.cpp, 0.1.14)
static void video_vbl_checked(void)
{
	VideoVBL();
	ppc_fp_host_env_check();
}

// Handle MacOS interrupt
void sheepshaver_cpu::interrupt(uint32 entry)
{
#if EMUL_TIME_STATS
	ppc_interrupt_count++;
	const clock_t interrupt_start = clock();
#endif

	// Save program counters and branch registers
	uint32 saved_pc = pc();
	uint32 saved_lr = lr();
	uint32 saved_ctr= ctr();
	uint32 saved_sp = gpr(1);

	// FPU and AltiVec state: on a real Mac the nanokernel saves it (lazily) when
	// interrupt code uses it, so the interrupted program never sees a change.
	// Here interrupt code runs on the same registers: keep a copy (about 800 bytes).
#if SSS_COMMON_ENGINE
	engine_take_fp();
#endif
	ppc_fp_host_env_check();			// host code may have run just before
	ppc_fp_settle_fpscr(fpscr());		// FR/FI of the interrupted program's last op
	uint64 saved_fpr[32];
	powerpc_vr saved_vr[32];
	for (int i = 0; i < 32; i++) {
		saved_fpr[i] = fpr_dw(i);
		saved_vr[i] = vr(i);
	}
	const uint32 saved_fpscr = fpscr();
	const uint32 saved_vscr = vscr().get();

	// Initialize stack pointer to SheepShaver alternate stack base
	gpr(1) = SignalStackBase() - 64;

	// Build trampoline to return from interrupt
	SheepVar32 trampoline = POWERPC_EXEC_RETURN;

	// Prepare registers for nanokernel interrupt routine
	WriteMacInt32(KERNEL_DATA_BASE + 0x004, gpr(1));
	WriteMacInt32(KERNEL_DATA_BASE + 0x018, gpr(6));

	gpr(6) = ReadMacInt32(KERNEL_DATA_BASE + 0x65c);
	assert(gpr(6) != 0);
	WriteMacInt32(gpr(6) + 0x13c, gpr(7));
	WriteMacInt32(gpr(6) + 0x144, gpr(8));
	WriteMacInt32(gpr(6) + 0x14c, gpr(9));
	WriteMacInt32(gpr(6) + 0x154, gpr(10));
	WriteMacInt32(gpr(6) + 0x15c, gpr(11));
	WriteMacInt32(gpr(6) + 0x164, gpr(12));
	WriteMacInt32(gpr(6) + 0x16c, gpr(13));

	gpr(1)  = KernelDataAddr;
	gpr(7)  = ReadMacInt32(KERNEL_DATA_BASE + 0x660);
	gpr(8)  = 0;
	gpr(10) = trampoline.addr();
	gpr(12) = trampoline.addr();
	gpr(13) = get_cr();

	// rlwimi. r7,r7,8,0,0
	uint32 result = op_ppc_rlwimi::apply(gpr(7), 8, 0x80000000, gpr(7));
	record_cr0(result);
	gpr(7) = result;

	gpr(11) = 0xf072; // MSR (SRR1)
	cr().set((gpr(11) & 0x0fff0000) | (get_cr() & ~0x0fff0000));

	// What this interrupt stops, for the profile if Mac OS dies in it (0.1.29)
	irq_cur_pc = saved_pc;
	irq_cur_lr = saved_lr;
	irq_cur_68k = ReadMacInt32(XLM_RUN_MODE) == MODE_68K ? gpr(24) : 0;
	irq_cur_t = prof_t_now;
	irq_kernel_count++;

	// Enter nanokernel
	irq_kernel_depth++;
	exec_depth_enter(trampoline.addr(), 'I', entry, gpr(1));
	execute(entry);
	exec_depth_leave(this);
	irq_kernel_depth--;

	// Restore program counters and branch registers
	pc() = saved_pc;
	lr() = saved_lr;
	ctr()= saved_ctr;
	gpr(1) = saved_sp;
	for (int i = 0; i < 32; i++) {
		fpr_dw(i) = saved_fpr[i];
		vr(i) = saved_vr[i];
	}
	ppc_fp_restore_fpscr(fpscr(), saved_fpscr);
	vscr().set(saved_vscr);
#if SSS_COMMON_ENGINE
	engine_fp_here = engine_on;			// r82: these are the right ones, to give back. Not said
#endif									// until r81: a program lost its vector registers (IrqCheck)

#if EMUL_TIME_STATS
	interrupt_time += (clock() - interrupt_start);
#endif
}

// Execute 68k routine
void sheepshaver_cpu::execute_68k(uint32 entry, M68kRegisters *r)
{
#if EMUL_TIME_STATS
	exec68k_count++;
	const clock_t exec68k_start = clock();
#endif

	// The run mode found here is given back at the end (0.1.37; it was
	// always EMUL_OP, wrong when a routine called from native code got here)
	const uint32 mode_in = ReadMacInt32(XLM_RUN_MODE);

	// 68k code while the kernel's record says native code runs: a Mixed
	// Mode call from it would make the kernel switch from the native
	// context to itself and loop for ever (see kernel_native_current). For
	// the duration the record says the 68k emulator runs, as after a real
	// switch; the emulator's own saved state (suspended where it called the
	// native code) is kept and put back with the record (0.1.37). Right in
	// both cases: native code really runs (a native routine, or 0.1.36's
	// clock tick run as an EMUL_OP inside native code: stale run mode, see
	// the end), or the record was wrong (the KCall stub or the next tick in
	// 68k mode then sets it right for good). Setting it right here instead
	// would lose the emulator's saved state in the first case
	const uint32 kd = KERNEL_DATA_BASE;
	const bool native_ctx = kernel_native_current();
	// r80: and what the 68k emulator keeps while native code runs, which any
	// native call made by our 68k code writes over: the native context block,
	// and the registers of the 68k code that called the native code (D0-D7,
	// A0-A6, pc, one more; EmulatorData+0x708 says where). They were lost
	// until now: that 68k code went on with other registers and wrote
	// anywhere (UX fixer d11 calls 'SSSw' from Mac OS's event filter, 68k
	// code: a crash each time; a 68k program whose window UX fixer d9 or d10
	// moved: the same). Apple's emulator does this too before it runs an
	// interrupt inside native code (ROM+36e198: the whole block on the stack)
	uint32 sys_cb[KCB_SIZE / 4], nat_cb[KCB_SIZE / 4], regs68k[17];
	uint32 k65c = 0, k660 = 0, k664 = 0, scp = 0, regs_at = 0;
	if (native_ctx) {
		if (!x68n_count++) {
			x68n_t = prof_t_now;
			x68n_op = prof_host_op;
			x68n_entry = entry;
			x68n_mode = mode_in;
		}
		scp = ReadMacInt32(kd + 0x658);
		k65c = ReadMacInt32(kd + 0x65c);
		k660 = ReadMacInt32(kd + 0x660);
		k664 = ReadMacInt32(kd + 0x664);
		regs_at = ReadMacInt32(kd + 0x1708);
		if (regs_at < kd + 0x1000 || regs_at > kd + 0x2000 - sizeof(regs68k))
			regs_at = kd + 0x1740;			// where ROM 1.6 has them
		for (uint32 i = 0; i < KCB_SIZE / 4; i++) {
			sys_cb[i] = ReadMacInt32(scp + 4 * i);
			nat_cb[i] = ReadMacInt32(k65c + 4 * i);
		}
		for (uint32 i = 0; i < 17; i++)
			regs68k[i] = ReadMacInt32(regs_at + 4 * i);
		WriteMacInt32(kd + 0x65c, scp);
		WriteMacInt32(kd + 0x660, (ReadMacInt32(scp) & 0xff00ffff) | (k660 & 0x007f0000) | 0x00800000);
		WriteMacInt32(kd + 0x664, ReadMacInt32(scp + 4));
	}

	// Save program counters and branch registers
	uint32 saved_pc = pc();
	uint32 saved_lr = lr();
	uint32 saved_ctr= ctr();
	uint32 saved_cr = get_cr();
	const int prof_saved = prof_where;		// profiler: Mac code again
	prof_where = PROF_GUEST;

	// Create MacOS stack frame
	// FIXME: make sure MacOS doesn't expect PPC registers to live on top
	uint32 sp = gpr(1);
	gpr(1) -= 56;
	WriteMacInt32(gpr(1), sp);

	// Save PowerPC registers
	uint32 saved_GPRs[19];
	memcpy(&saved_GPRs[0], &gpr(13), sizeof(uint32)*(32-13));
#if SAVE_FP_EXEC_68K
	double saved_FPRs[18];
#if SSS_COMMON_ENGINE
	engine_take_fp();
#endif
	memcpy(&saved_FPRs[0], &fpr(14), sizeof(double)*(32-14));
#endif

	// Setup registers for 68k emulator
	// Supervisor mode. And, with the 68k DR on, cr1.eq: its translations must
	// follow the memory (r77). The emulator, and native code that calls it back
	// (EmulatorData+0x7a4, asking +0x7b8 = cr1 at the last native call), tell
	// the DR of every change of 68k code only when this bit is set. Without it
	// a change made here was not told, nor, after an interrupt taken by native
	// code, any change made by the rest of that native call (a BlockMove of
	// code): old translations then ran over new code, and a start-up now and
	// then ended in a crash somewhere (manual 6). eq without so is Apple's own
	// state for "not run by the DR, its cache kept right" (selector $12 = 2)
	cr().set(CR_SO_field<2>::mask() | (DREmulatorReady ? CR_EQ_field<1>::mask() : 0));
	for (int i = 0; i < 8; i++)					// d[0]..d[7]
	  gpr(8 + i) = r->d[i];
	for (int i = 0; i < 7; i++)					// a[0]..a[6]
	  gpr(16 + i) = r->a[i];
	gpr(23) = 0;
	gpr(24) = entry;
	// MSB of SR, with its supervisor bit: it must agree with the supervisor
	// flag set in CR above (r68). 68k programs run in user mode (bit clear,
	// the supervisor stack pointer waiting in EmulatorData+0x4c). Called from
	// one of their EMUL_OPs, the routine had the flag without the bit: an
	// interrupt during it was taken as "already supervisor" (no change of
	// stack), and its RTE, finding the bit clear in the saved SR, "went back
	// to user mode" by exchanging the stacks: the program continued on the
	// top of the supervisor stack and returned into whatever lies above it
	// (issues 10 and 12: Sound control panel, addresses made of text).
	gpr(25) = ReadMacInt32(XLM_68K_R25) | 0x20;
	gpr(26) = 0;
	gpr(28) = 0;								// VBR
	gpr(29) = ReadMacInt32(KERNEL_DATA_BASE + 0x1074);		// Pointer to opcode table
	gpr(30) = ReadMacInt32(KERNEL_DATA_BASE + 0x1078);		// Address of emulator
	gpr(31) = KernelDataAddr + 0x1000;

	// Push return address (points to EXEC_RETURN opcode) on stack
	gpr(1) -= 4;
	WriteMacInt32(gpr(1), XLM_EXEC_RETURN_OPCODE);
	
	// ends at the dispatch entry of M68K_EXEC_RETURN, which holds EXEC_RETURN
	// (noted here: the profile's loop log shows the caller's run mode)
	exec_depth_enter(ReadMacInt32(KERNEL_DATA_BASE + 0x1074) + M68K_EXEC_RETURN * 8, '6', entry, gpr(1));

	// Rentering 68k emulator
	WriteMacInt32(XLM_RUN_MODE, MODE_68K);

	// Set r0 to 0 for 68k emulator
	gpr(0) = 0;

	// Execute 68k opcode
	uint32 opcode = ReadMacInt16(gpr(24));
	gpr(27) = (int32)(int16)ReadMacInt16(gpr(24) += 2);
	gpr(29) += opcode * 8;
	execute(gpr(29));
	exec_depth_leave(this);

	// Save r25 (contains current 68k interrupt level)
	WriteMacInt32(XLM_68K_R25, gpr(25));

	// The kernel's record and the emulator's saved state as they were
	if (native_ctx) {
		for (uint32 i = 0; i < KCB_SIZE / 4; i++) {
			WriteMacInt32(scp + 4 * i, sys_cb[i]);
			WriteMacInt32(k65c + 4 * i, nat_cb[i]);
		}
		for (uint32 i = 0; i < 17; i++)
			WriteMacInt32(regs_at + 4 * i, regs68k[i]);
		WriteMacInt32(kd + 0x65c, k65c);
		WriteMacInt32(kd + 0x660, k660);
		WriteMacInt32(kd + 0x664, k664);
	}

	// Back to the caller's run mode (EMUL_OP for EMUL_OP routines)
	WriteMacInt32(XLM_RUN_MODE, mode_in);

	// Save 68k registers
	for (int i = 0; i < 8; i++)					// d[0]..d[7]
	  r->d[i] = gpr(8 + i);
	for (int i = 0; i < 7; i++)					// a[0]..a[6]
	  r->a[i] = gpr(16 + i);

	// Restore PowerPC registers
	memcpy(&gpr(13), &saved_GPRs[0], sizeof(uint32)*(32-13));
#if SAVE_FP_EXEC_68K
#if SSS_COMMON_ENGINE
	engine_take_fp();
#endif
	memcpy(&fpr(14), &saved_FPRs[0], sizeof(double)*(32-14));
#endif

	// Cleanup stack
	gpr(1) += 56;

	// Restore program counters and branch registers
	pc() = saved_pc;
	lr() = saved_lr;
	ctr()= saved_ctr;
	set_cr(saved_cr);
	prof_where = prof_saved;

#if EMUL_TIME_STATS
	exec68k_time += (clock() - exec68k_start);
#endif
}

// Call MacOS PPC code
uint32 sheepshaver_cpu::execute_macos_code(uint32 tvect, int nargs, uint32 const *args)
{
#if EMUL_TIME_STATS
	macos_exec_count++;
	const clock_t macos_exec_start = clock();
#endif

	// Save program counters and branch registers
	uint32 saved_pc = pc();
	uint32 saved_lr = lr();
	uint32 saved_ctr= ctr();

	// Build trampoline with EXEC_RETURN
	SheepVar32 trampoline = POWERPC_EXEC_RETURN;
	lr() = trampoline.addr();

	gpr(1) -= 64;								// Create stack frame
	uint32 proc = ReadMacInt32(tvect);			// Get routine address
	uint32 toc = ReadMacInt32(tvect + 4);		// Get TOC pointer

	// Save PowerPC registers
	uint32 regs[8];
	regs[0] = gpr(2);
	for (int i = 0; i < nargs; i++)
		regs[i + 1] = gpr(i + 3);

	// Prepare and call MacOS routine
	gpr(2) = toc;
	for (int i = 0; i < nargs; i++)
		gpr(i + 3) = args[i];
	exec_depth_enter(trampoline.addr(), 'M', proc, gpr(1));
	execute(proc);
	exec_depth_leave(this);
	uint32 retval = gpr(3);

	// Restore PowerPC registers
	for (int i = 0; i <= nargs; i++)
		gpr(i + 2) = regs[i];

	// Cleanup stack
	gpr(1) += 64;

	// Restore program counters and branch registers
	pc() = saved_pc;
	lr() = saved_lr;
	ctr()= saved_ctr;

#if EMUL_TIME_STATS
	macos_exec_time += (clock() - macos_exec_start);
#endif

	return retval;
}

// Execute ppc routine
inline void sheepshaver_cpu::execute_ppc(uint32 entry)
{
	// Save branch registers
	uint32 saved_lr = lr();

	SheepVar32 trampoline = POWERPC_EXEC_RETURN;
	WriteMacInt32(trampoline.addr(), POWERPC_EXEC_RETURN);
	lr() = trampoline.addr();

	exec_depth_enter(trampoline.addr(), 'P', entry, gpr(1));
	execute(entry);
	exec_depth_leave(this);

	// Restore branch registers
	lr() = saved_lr;
}

JIT_ABI void sheepshaver_cpu::call_get_resource(powerpc_cpu * cpu, uint32 old_get_resource) {
	static_cast<sheepshaver_cpu *>(cpu)->get_resource(old_get_resource);
}

// Resource Manager thunk
inline void sheepshaver_cpu::get_resource(uint32 old_get_resource)
{
	uint32 type = gpr(3);
	int16 id = gpr(4);

	// Create stack frame
	gpr(1) -= 56;

	// Call old routine
	execute_ppc(old_get_resource);

	// Call CheckLoad()
	uint32 handle = gpr(3);
	check_load_invoc(type, id, handle);
	gpr(3) = handle;

	// Cleanup stack
	gpr(1) += 56;
}


/**
 *		SheepShaver CPU engine interface
 **/

// PowerPC CPU emulator
static sheepshaver_cpu *ppc_cpu = NULL;
#if SSS_COMMON_ENGINE
extern "C" void ce_on_sheep(uint32_t opcode, uint32_t pc) { ppc_cpu->engine_sheep(opcode, pc); }
extern "C" void ce_on_irq(void) { ppc_cpu->engine_irq(); }
extern "C" void ce_on_other(uint32_t pc) { ppc_cpu->engine_other(pc); }
#endif

// Registers and kernel state when Mac OS stops (0.1.29): profile record
static void mac_stop_note(int kind)
{
	sheepshaver_cpu * const c = ppc_cpu;
	mac_stop_t &m = mac_stop;
	m.kind = kind;
	m.t = prof_t_now;
	m.pc = c->prof_pc();
	m.lr = c->prof_lr();
	m.ctr = c->prof_ctr();
	m.cr = c->get_cr();
	m.r1 = c->prof_gpr(1);
	m.r6 = c->prof_gpr(6);
	m.r7 = c->prof_gpr(7);
	m.r24 = c->prof_gpr(24);
	m.mode = kind == 1 ? emul_op_prev_mode : ReadMacInt32(XLM_RUN_MODE);	// (1: from an EMUL_OP)
	m.nest = ReadMacInt32(XLM_IRQ_NEST);
	m.kflags = ReadMacInt32(KERNEL_DATA_BASE + 0x660);
	m.kmask = ReadMacInt32(KERNEL_DATA_BASE + 0x664);
	m.depth = exec_depth;
	m.kdepth = irq_kernel_depth;
	m.irq_t = irq_cur_t;
	m.irq_pc = irq_cur_pc;
	m.irq_lr = irq_cur_lr;
	m.irq_68k = irq_cur_68k;
	// Code worth seeing: a kernel crash during an interrupt, what that
	// interrupt stopped (else the kernel's check that called it); a stray
	// return, where it came from (68k: the 68k pc; else lr)
	const uint32 from = kind == 1 ? (m.kdepth ? m.irq_pc : m.lr) : m.mode == MODE_68K ? (m.r24 & ~1u) : m.lr;
	m.at = (from & ~1u) - 16;
	for (int i = 0; i < 16; i++)
		m.code[i] = mac_readable(m.at + 4 * i) ? ReadMacInt32(m.at + 4 * i) : 0;
}

// EXEC_RETURN ends a call ShapeShiftShaver made into Mac OS (a 68k routine,
// a PowerPC routine, an interrupt). Reached outside any call, it ends the
// main loop: ShapeShiftShaver vanished without a word ("the emulator's main
// loop returned", M4, 8 Dec, Photoshop idle). Mac OS got there by a jump
// gone wrong (old return address, stale pointer): a crash. Say so (0.1.29).
static void exec_return_check(uint32 pc)
{
	xret_last_pc = pc;							// profile of a main loop that returned (0.1.37)
	xret_last_depth = exec_depth;
	xret_last_t = prof_t_now;
	loop_note('R', pc, exec_depth > 0 && exec_depth <= 32 ? xret_expect[exec_depth - 1] : 0, 0);
	if (exec_depth > 0 && exec_depth <= 32) {
		xret_last_enter_t = xret_enter_t[exec_depth - 1];
		xret_last_enter_kind = xret_enter_kind[exec_depth - 1];
		xret_last_enter_entry = xret_enter_entry[exec_depth - 1];
	}
	if (exec_depth != 0) {						// inside a call: its own return point? (0.1.35)
		const int d = exec_depth;
		const uint32 want = d <= 32 ? xret_expect[d - 1] : pc;
		// the 68k emulator's table also sits 1 MB lower, in the ROM itself (same
		// bytes): Mac OS used it when the ROM was not on a 2 MB boundary (0.1.39)
		const bool table_twin = want - ROMBase - 0x480000 < 0x80000 && pc == want - 0x100000;
		if (pc != want && !table_twin && !xret_count++) {
			xret_t = prof_t_now;
			xret_hit = pc;
			xret_want = want;
			xret_depth = d;
			xret_owner = 0;						// 1-based loop that owns pc; 0 = none (freed)
			for (int i = 0; i < d && i < 32; i++)
				if (xret_expect[i] == pc)
					xret_owner = i + 1;
			xret_mode = ReadMacInt32(XLM_RUN_MODE);
		}
		return;
	}
	mac_stop_note(2);
	const mac_stop_t &m = mac_stop;
	char why[300], msg[1000];
	snprintf(why, sizeof(why), "Mac OS ran into ShapeShiftShaver's return instruction outside a call, "
			 "a crash (pc %08x, lr %08x, 68k pc %08x)", m.pc, m.lr, m.r24);
	SetQuitReason(why);
	snprintf(msg, sizeof(msg), "Mac OS has crashed: it jumped into ShapeShiftShaver's own return "
			 "instruction (pc %08x, lr %08x, 68k pc %08x), outside any call that uses it.\n\n"
			 "A real Mac would show a system error there. ShapeShiftShaver quits now: disks "
			 "closed, profile written (please send it).", m.pc, m.lr, m.r24);
	fprintf(stderr, "%s\n", msg);
	if (!getenv("SSS_NO_ALERTS"))
		ErrorAlert(msg);
}
#if PPC_ENABLE_JIT
static void JIT_ABI jit_exec_return_check(uint32 pc) { exec_return_check(pc); }
#endif

// An interrupt held back (HandleInterrupt, emulator thread): profile record
static void irq_note_held(const powerpc_registers *r, uint32 kflags)
{
	const double t = prof_t_now;
	if (!irq_held_count++) {
		irq_held_t0 = t;
		irq_held_pc = r->pc;
		irq_held_lr = r->lr;
		irq_held_68k = r->gpr[24];
		irq_held_flags = kflags;
		irq_held_run_t = t;
	}
	if (t - irq_held_t1 > 0.1)					// not the tick before: a new run
		irq_held_run_t = t;
	irq_held_t1 = t;
	if (t - irq_held_run_t > irq_held_run_max)
		irq_held_run_max = t - irq_held_run_t;
}

// The kernel's record of which context runs (flags bit 0x00800000 = its 68k
// emulator's; KDP.ContextPtr 0x65c vs SysContextPtr 0x658) against
// ShapeShiftShaver's run mode, at an interrupt in the outermost CPU loop,
// outside the kernel, interrupts on: they must agree there. The first
// mismatch of each kind is kept for the profile (emulator thread, 0.1.35)
static void kbook_check(const powerpc_registers *r)
{
	const uint32 mode = ReadMacInt32(XLM_RUN_MODE);
	if (mode != MODE_68K && mode != MODE_NATIVE)
		return;
	const uint32 flags = ReadMacInt32(KERNEL_DATA_BASE + 0x660);
	const uint32 cp = ReadMacInt32(KERNEL_DATA_BASE + 0x65c), scp = ReadMacInt32(KERNEL_DATA_BASE + 0x658);
	if (!cp || !scp)
		return;									// kernel not set up yet
	const bool sys = flags & 0x00800000;
	int kind = -1;
	if (mode == MODE_NATIVE && sys)
		kind = 0;
	else if (mode == MODE_68K && !sys)
		kind = 1;
	else if ((cp == scp) != sys)
		kind = 2;
	if (kind < 0)
		return;
	kbook_t &k = kbook[kind];
	if (k.n++)
		return;
	if (!kbook_log_n)							// the first of any kind: what came before
		for (int i = 16; i > 0; i--)
			if (irq_log_i >= (uint32)i)
				kbook_log[kbook_log_n++] = irq_log[(irq_log_i - i) & 31];
	k.t = prof_t_now;
	k.pc = r->pc;
	k.lr = r->lr;
	k.r24 = r->gpr[24];
	k.mode = mode;
	k.flags = flags;
	k.enables = ReadMacInt32(KERNEL_DATA_BASE + 0x664);
	k.cp = cp;
	k.scp = scp;
	k.cp_pc = mac_readable(cp + 0xfc) ? ReadMacInt32(cp + 0xfc) : 0xdeadbeef;	// saved PC, LR
	k.cp_lr = mac_readable(cp + 0xec) ? ReadMacInt32(cp + 0xec) : 0xdeadbeef;
	k.scp_pc = mac_readable(scp + 0xfc) ? ReadMacInt32(scp + 0xfc) : 0xdeadbeef;
}

// Mac OS's kernel stops Mac OS for good: its SystemCrash, whose first
// instruction is patched to EMUL_OP SYSTEM_CRASH (rom_patches.cpp). A real
// Mac freezes; ShapeShiftShaver froze too, its window dead until a force
// quit. Now: say so, offer a restart, quit cleanly (emulator thread, 0.1.29).
void MacOSKernelCrash(void)
{
	mac_stop_note(1);
	const mac_stop_t &m = mac_stop;
	char why[300], during[300] = "", msg[1400];
	if (m.kdepth)
		snprintf(during, sizeof(during), " while ShapeShiftShaver was handing it an interrupt "
				 "(the code it stopped: pc %08x, lr %08x)", m.irq_pc, m.irq_lr);
	snprintf(why, sizeof(why), "Mac OS's kernel stopped Mac OS (SystemCrash, from %08x; kernel flags %08x %08x%s)",
			 m.lr, m.kflags, m.kmask, m.kdepth ? "; during an interrupt" : "");
	SetQuitReason(why);
	snprintf(msg, sizeof(msg), "Mac OS has crashed: its kernel stopped it (\"SystemCrash\": one of its "
			 "checks failed%s). A real Mac freezes there and must be restarted.\n\n"
			 "ShapeShiftShaver closes the disks properly and writes the profile (please send it).", during);
	fprintf(stderr, "%s\n", msg);
	int choice = 0;
	if (!getenv("SSS_NO_ALERTS")) {
#ifdef USE_SDL_VIDEO
		choice = VideoAskChoice(msg, "Quit", "Restart Mac OS");
		if (choice < 0)
#endif
			ErrorAlert(msg);
	}
	if (choice == 1)
		RelaunchRequested = true;				// a fresh ShapeShiftShaver, as after Restart (0.1.20)
	QuitEmulator();
}

#if PPC_ENABLE_JIT
extern int ppc_jit_inval_src;					// ppc-cpu.cpp: profiler, who asks
#endif

void FlushCodeCache(uintptr start, uintptr end)
{
	D(bug("FlushCodeCache(%08x, %08x)\n", start, end));
#if PPC_ENABLE_JIT
	ppc_jit_inval_src = 1;						// Mac OS (MakeExecutable) or a patch
#endif
	ppc_cpu->invalidate_cache_range(start, end);
#if SSS_COMMON_ENGINE
	if (engine_on)
		ce_flush(start, end);
#endif
#if PPC_ENABLE_JIT
	ppc_jit_inval_src = 0;
#endif
}

// Dump PPC registers
static void dump_registers(void)
{
	ppc_cpu->dump_registers();
}

// Dump log
static void dump_log(void)
{
	ppc_cpu->dump_log();
}

// Can ShapeShiftShaver read these 4 bytes of Mac memory? Reading an unmapped
// page in the fault handler crashed it (Catalina, 7 Dec: a dump of the code at
// a pc where no memory was). write() says EFAULT instead of faulting: a safe
// probe, also allowed in a signal handler. (0.1.24)
static bool host_readable(const void *p)
{
#ifdef _WIN32
	MEMORY_BASIC_INFORMATION mbi;
	return VirtualQuery(p, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT
		&& !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
#else
	static int fd[2] = {-1, -1};
	if (fd[0] < 0) {
		if (pipe(fd) < 0)
			return true;						// cannot probe: as before
		for (int i = 0; i < 2; i++) {
			fcntl(fd[i], F_SETFL, O_NONBLOCK);
			fcntl(fd[i], F_SETFD, FD_CLOEXEC);
		}
	}
	const int saved = errno;
	const bool ok = write(fd[1], p, 4) == 4 || errno != EFAULT;
	uint8 b[64];
	while (read(fd[0], b, sizeof(b)) > 0)
		;										// keep the pipe empty
	errno = saved;
	return ok;
#endif
}

// r81: this program itself lies below 4 GB too, where a Mac program that jumps
// anywhere finds it (Windows: from 4 MB): that is not the Mac's memory
#if defined(__linux__) && !defined(__aarch64__)
extern "C" const char __ehdr_start[], _end[];		// the linker's
#endif
static bool own_image(const void *p)
{
#ifdef _WIN32
	MEMORY_BASIC_INFORMATION mbi;
	return VirtualQuery(p, &mbi, sizeof(mbi)) && mbi.Type == MEM_IMAGE;
#elif defined(__linux__) && !defined(__aarch64__)
	return (const char *)p >= __ehdr_start && (const char *)p < _end;
#else
	return false;
#endif
}

static bool mac_readable(uint32 addr)
{
	const void * const p = Mac2HostAddr(addr);	// low memory and kernel data redirected (into this program, on Linux)
	return host_readable(p) && !((uintptr)p == addr && own_image(p));
}

static int read_mem(bfd_vma memaddr, bfd_byte *myaddr, int length, struct disassemble_info *info)
{
	Mac2Host_memcpy(myaddr, memaddr, length);
	return 0;
}

static void dump_disassembly(const uint32 pc, const int prefix_count, const int suffix_count)
{
	struct disassemble_info info;
	INIT_DISASSEMBLE_INFO(info, stderr, fprintf);
	info.read_memory_func = read_mem;

	const int count = prefix_count + suffix_count + 1;
	const uint32 base_addr = pc - prefix_count * 4;
	for (int i = 0; i < count; i++) {
		const bfd_vma addr = base_addr + i * 4;
		fprintf(stderr, "%s0x%8llx:  ", addr == pc ? " >" : "  ", addr);
		if (mac_readable((uint32)addr))
			print_insn_ppc(addr, &info);
		else
			fprintf(stderr, "(no memory here)");
		fprintf(stderr, "\n");
	}
}

sigsegv_return_t sigsegv_handler(sigsegv_info_t *sip)
{
#if ENABLE_VOSF
	// Handle screen fault
	extern bool Screen_fault_handler(sigsegv_info_t *sip);
	if (Screen_fault_handler(sip))
		return SIGSEGV_RETURN_SUCCESS;
#endif

	uintptr addr = (uintptr)sigsegv_get_fault_address(sip);
#if SSS_COMMON_ENGINE
	if (vm_mirror && addr - vm_mirror < (uintptr)1 << 32)	// the common engine's view of the same memory
		addr -= vm_mirror;
#endif
	sheepshaver_cpu * const cpu = ppc_cpu;
	if (!cpu)
		return SIGSEGV_RETURN_FAILURE;			// (r77) nothing of the Mac runs yet: an ordinary crash
#if HAVE_SIGSEGV_SKIP_INSTRUCTION
	// Ignore writes to ROM
	if ((addr - (uintptr)ROMBaseHost) < ROM_SIZE)
		return SIGSEGV_RETURN_SKIP_INSTRUCTION;

	// Get program counter of target CPU
#if SSS_COMMON_ENGINE
	const bool in_engine = engine_on && ce_busy();	// translated code, or its translator at a wild pc
	if (in_engine)
		cpu->engine_take();						// ours are those of the last call
#else
	const bool in_engine = false;
#endif
	const uint32 pc = cpu->pc();
	
	// Fault in Mac ROM or RAM? (0.1.24: also in the DR emulator's own code,
	// which went to the fatal path below)
	bool mac_fault = (pc >= ROMBase && pc < (ROMBase + ROM_AREA_SIZE)) || (pc >= RAMBase && pc < (RAMBase + RAMSize)) || (pc >= DR_CACHE_BASE && pc < (DR_CACHE_BASE + DR_CACHE_SIZE))
		|| (DREmulatorReady && pc - DR_EMULATOR_BASE < DR_EMULATOR_SIZE) || in_engine;
	if (mac_fault) {
#if SSS_COMMON_ENGINE
		// r81: a program jumped where nothing is, and the engine's translator
		// reads its code there: a blank page, an unknown instruction, which
		// comes to engine_other. (Skipped, the read crashed the translator)
		const uint32 at = Host2MacAddr((uint8 *)addr);
		if (in_engine && (at ^ pc) >> 12 == 0 && !mac_readable(pc) && vm_mirror_blank(at))
			return SIGSEGV_RETURN_SUCCESS;
#endif

		// "VM settings" during MacOS 8 installation
		if (pc == ROMBase + 0x488160 && cpu->gpr(20) == 0xf8000000)
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
	
		// MacOS 8.5 installation
		else if (pc == ROMBase + 0x488140 && cpu->gpr(16) == 0xf8000000)
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
	
		// MacOS 8 serial drivers on startup
		else if (pc == ROMBase + 0x48e080 && (cpu->gpr(8) == 0xf3012002 || cpu->gpr(8) == 0xf3012000))
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
	
		// MacOS 8.1 serial drivers on startup
		else if (pc == ROMBase + 0x48c5e0 && (cpu->gpr(20) == 0xf3012002 || cpu->gpr(20) == 0xf3012000))
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
		else if (pc == ROMBase + 0x4a10a0 && (cpu->gpr(20) == 0xf3012002 || cpu->gpr(20) == 0xf3012000))
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
	
		// MacOS 8.6 serial drivers on startup (with DR Cache and OldWorld ROM)
		else if ((pc - DR_CACHE_BASE) < DR_CACHE_SIZE && (cpu->gpr(16) == 0xf3012002 || cpu->gpr(16) == 0xf3012000))
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
		else if ((pc - DR_CACHE_BASE) < DR_CACHE_SIZE && (cpu->gpr(20) == 0xf3012002 || cpu->gpr(20) == 0xf3012000))
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;

		// Ignore writes to the zero page
		else if ((uint32)(addr - SheepMem::ZeroPage()) < (uint32)SheepMem::PageSize())
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;

		// Ignore all other faults, if requested (counted for the profile:
		// on a real Mac such an access is usually a crash, 0.1.15)
		if (PrefsFindBool("ignoresegv")) {
			if (DREmulatorReady && pc - DR_EMULATOR_BASE < DR_EMULATOR_SIZE && !prof_dr_regs[8]) {
				const uint32 v[8] = { pc, cpu->lr(), cpu->gpr(3), cpu->gpr(4), cpu->gpr(5), cpu->gpr(6), cpu->gpr(7), cpu->gpr(31) };
				for (int i = 0; i < 8; i++)
					prof_dr_regs[i] = v[i];
				prof_dr_regs[8] = 1;
			}
			const uint32 wild = Host2MacAddr((uint8 *)addr);
			if (!prof_first68.pc && wild >= RAMSize && in_68k_emulator(pc))
				regs68_note(prof_first68, pc, &cpu->gpr(0));
			prof_note_fault(pc, wild, &cpu->gpr(0), cpu->lr(),	// Mac address (if in its space)
							(uintptr)sigsegv_get_fault_instruction_address(sip));
			// r81: the program goes round in circles through nothing (Acrobat
			// Reader quitting, Mac Pro, 26 Dec: 2.2 million in 25 s and Mac OS
			// dead). A few thousand can be a test of the memory; 50,000 in 5 s
			// cannot: stopped as a real Mac does at the first (crash_stop)
			if (!wild_run++)
				wild_run_us = GetTicks_usec();
			else if (wild_run >= 50000) {
				wild_run = 0;
				if (GetTicks_usec() - wild_run_us < 5000000) {
					crash_stop_wild = true;
					cpu->spcflags().set(SPCFLAG_CPU_CRASH_STOP);
				}
			}
			return SIGSEGV_RETURN_SKIP_INSTRUCTION;
		}
	}
#else
#error "FIXME: You don't have the capability to skip instruction within signal handlers"
#endif

	return SIGSEGV_RETURN_FAILURE;				// sigsegv_fatal
}

// A memory fault that cannot be passed over: say where, end in order. (r77:
// called by sigsegv.cpp, so also for an instruction it cannot skip)
void sigsegv_fatal(sigsegv_info_t *sip)
{
	const uint32 pc = ppc_cpu->pc();
	fprintf(stderr, "SIGSEGV\n");
	fprintf(stderr, "  pc %p\n", sigsegv_get_fault_instruction_address(sip));
	fprintf(stderr, "  ea %p\n", sigsegv_get_fault_address(sip));
	dump_registers();
	dump_log();
	dump_disassembly(pc, 8, 8);

	enter_mon();
#if HAVE_MACH_EXCEPTIONS
	// The faulting thread is suspended while this exception-server thread runs.
	// QuitEmulator() would destroy SDL/AppKit windows off the main thread;
	// dispatching shutdown to the suspended thread would deadlock instead.
	// Let the Mach backend forward the original exception.
#else
	// 0.1.66: a Mac program that jumped to a nil address and then faulted
	// there is not ShapeShiftShaver's own crash (Windows, Gaia, 16 Dec: the
	// fault path takes only RAM, ROM and DR pcs as Mac code; skipping more
	// garbage could write into other programs' memory, so it still stops)
	SetQuitReason(pc < 0x3000 ? "a Mac program ran at a nil address and made a memory fault: emulation stopped (see Crash evidence)"
							  : "ShapeShiftShaver itself crashed (memory fault in its own code)");
	QuitEmulator();
#endif
}

/*
 *  B0 profiler (0.1.5), setting "profile true". A thread samples every 2 ms
 *  where the emulator is: idle, a SheepShaver routine (disk, network, video,
 *  sound...), 68k code (run by Mac OS's own 68k emulator) or PowerPC code,
 *  and for PowerPC code the kind of instruction (FPU, AltiVec). Boot is told
 *  apart from the work after it (first mostly idle 5 s, after 10 s). At quit:
 *  ShapeShiftShaver-profile-YYYYMMDD-HHMMSS.txt (macOS, Windows: next to the
 *  app; Linux: home folder). Off: nothing runs, two stores per routine call.
 */
#include <thread>
#include <atomic>
#include <chrono>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <string>
#include <time.h>

#if PPC_ENABLE_JIT
extern volatile int ppc_jit_busy;				// ppc-cpu.cpp: compiling or invalidating
extern uint32 ppc_jit_blocks, ppc_jit_flushes, ppc_jit_full, ppc_jit_inval_bytes, ppc_jit_dispatches;
extern uint32 ppc_jit_inval_log[PPC_JIT_INVAL_LOG];
extern volatile uint32 ppc_jit_inval_n;
#endif
#ifdef USE_SDL_VIDEO
extern volatile uint32 prof_frames;				// video_sdl2.cpp: screen updates shown
#endif
extern uint32 idle_calls, idle_sleeps, idle_ends, idle_stale, idle_gaps, idle_naps;
extern uint64 idle_gap_us;
extern volatile uint64 ether_ack_wait_since;			// ether_unix.cpp: 0 = not waiting
extern volatile unsigned ether_sl_conns, ether_sl_to_mac, ether_sl_mac_wnd, ether_sl_to_host;
extern uint32 ether_ring_drops, ether_ring_waits;	// ether.cpp: slirp queues (Unix)
extern volatile unsigned ether_sl_connecting;		// ether.cpp: connections not answered yet
extern volatile unsigned ether_sl_ping[5];			// ether.cpp: Mac OS's pings (0.1.38)
extern volatile unsigned ether_sl_tcp[4];			// ether.cpp: slirp's TCP counters (0.1.39)
extern volatile uint64 ether_last_in_us, ether_last_out_us;	// last packets, each way
extern uint32 ether_lat_n, ether_ans_n, ether_net_n;		// ether.cpp: network timing
extern uint64 ether_lat_us, ether_ans_us, ether_net_us;	// emul_op.cpp: SynchIdleTime
extern uint32 ether_irq_n;									// ether.cpp: until Mac OS's network interrupt ran
extern uint64 ether_tcp_bytes[2], ether_tcp_burst_bytes[2], ether_tcp_turn_us[2], ether_tcp_win[2];	// ether.cpp: TCP shape
extern uint32 ether_tcp_bursts[2], ether_tcp_burst_max[2], ether_tcp_turns[2], ether_tcp_win_n[2];
extern uint64 ether_irq_us;
// 0.1.22: network events (ether.cpp), slirp thread's last turn, packets
// toward slirp put / taken (Unix), Open Transport's drops (ether.cpp)
extern uint32 ether_events_get(void (*fn)(void *ctx, uint64 us, const char *text), void *ctx);
extern void ether_event(const char *fmt, ...);
extern volatile uint64 ether_sl_turn_us;
extern volatile uint32 ether_m2s_put, ether_m2s_got;
extern int32 num_rx_dropped, num_rx_no_mem, num_rx_no_unitdata_mem, num_tx_buffer_full;
// 0.1.30: QuickDraw's blits and fills handed to us (gfxaccel.cpp)
extern uint32 nqd_blit_calls, nqd_blit_native, nqd_fill_calls, nqd_fill_native;
extern uint32 nqd_other_calls;							// gfxaccel.cpp: hooks with no handler (0.1.65)
extern uint32 nqd_stretch_native, nqd_stretch_clipped, nqd_stretch_left[8];	// gfxaccel.cpp: stretched CopyBits (r70)
extern uint64 nqd_stretch_bytes;
extern uint64 bm_native_calls, bm_native_bytes, bm_macos_calls;	// native BlockMove (0.1.46)
extern uint32 nqd_blit_refused[5], nqd_fill_refused[3], nqd_blit_refused_mode[64], nqd_fill_refused_mode[64];
extern uint64 nqd_blit_native_bytes, nqd_fill_native_bytes;
extern uint64 tm_task_calls, tm_late_sum_us, tm_late_max_us, tm_late_over_1ms;	// timer.cpp (0.1.58)
static uint64 prof_t0_us;							// host clock at the profile's start

namespace {
enum { P_IDLE, P_HOST, P_68K, P_PPC, P_JIT, P_N };
struct prof_tally {
	uint64 n[P_N];
	double fpu, vec, insns;						// PowerPC samples: instruction mix
	uint64 m68[4];								// 68k samples: interpretive emulator, DR translated code, DR's own code, other PowerPC code
	std::unordered_map<uint32, uint32> hot68, hotppc, host;
	std::unordered_map<uint32, uint32> m68nat;	// 68k mode, PowerPC code outside the 68k emulator
	std::unordered_map<uint32, uint32> hot68fine;	// 68k pc in 16-byte steps: the hot spot inside a hot block (0.1.21)
	std::unordered_map<uint32, uint32> inval;	// invalidations: page | 1 if asked by Mac OS
	prof_tally() : fpu(0), vec(0), insns(0) { for (int i = 0; i < P_N; i++) n[i] = 0; for (int i = 0; i < 4; i++) m68[i] = 0; }
};
// On the heap: an exit() that skips prof_stop() (crash, fatal error) must
// not run destructors under a live thread (std::terminate)
std::thread *prof_thr;
std::atomic<bool> prof_quit(false);
bool prof_on = false, prof_jit = false;
prof_tally *prof_all, *prof_work;				// whole run, after boot
std::vector<std::vector<uint32> > *prof_slices;	// 10 s each: P_N counts, then frames
// Hottest 68k and PowerPC code (256-byte blocks) of the current 10 s slice;
// per slice kept: 68k block, its samples, PowerPC block, its samples
std::unordered_map<uint32, uint32> *prof_slice_hot[2];
std::vector<uint32> *prof_slice_top;
// Start-up timeline (0.1.55): half-seconds from the emulator's start until
// 2 s after Mac OS's first idle moment (the desktop), 60 s at most: what
// ran, disk read, code compiled, hottest 68k and PowerPC code of each
enum { BT_N = 120 };
struct boot_tl_t {
	uint32 cat[BT_N][P_N];
	uint32 disk_kb[BT_N + 1], blocks[BT_N + 1];	// counters at each start, and at the end
	uint32 top[BT_N][4];						// 68k block, its samples, PowerPC block, its samples
	int last;									// last half-second started (-1: none)
	double end_t;								// stop then (-1: desktop not ready yet)
	bool done;
};
boot_tl_t *boot_tl;
std::unordered_map<uint32, uint32> *boot_tl_hot[2];
double prof_boot_end = -1, prof_secs = 0;
double prof_paused_s = 0;		// Mac OS paused by the Settings window (s; 0.1.25)
bool prof_set_idlewait;			// settings as the session started (Settings can change them)
static char prof_disks_desc[600];		// disks and shared folder as the session started, names only
static void prof_note_disks(void)		// 0.1.35: which settings and disks a profile is about
{
	size_t n = 0;
	const char *s;
	for (int i = 0; (s = PrefsFindString("disk", i)) != NULL; i++) {
		const bool ro = *s == '*';
		const char *name = s + ro, *sep = strrchr(name, '/');
#ifdef _WIN32
		const char *bs = strrchr(name, '\\');
		if (bs && (!sep || bs > sep))
			sep = bs;
#endif
		if (n < sizeof(prof_disks_desc))
			n += snprintf(prof_disks_desc + n, sizeof(prof_disks_desc) - n, "%s%s%s", i ? ", " : "",
						  sep ? sep + 1 : name, ro ? " (read-only)" : "");
	}
	if (!n)
		n = snprintf(prof_disks_desc, sizeof(prof_disks_desc), "none");
	s = PrefsFindString("extfs");
	const char *sep = s ? strrchr(s, '/') : NULL;
	if (n < sizeof(prof_disks_desc))
		n += snprintf(prof_disks_desc + n, sizeof(prof_disks_desc) - n, "; shared folder: %s",
				 s && *s ? (sep && sep[1] ? sep + 1 : s) : "none");
	// 0.1.51: CD-ROM driver and drives (physical drives keep their names: D:\, /dev/cdrom)
	if (n < sizeof(prof_disks_desc))
		n += snprintf(prof_disks_desc + n, sizeof(prof_disks_desc) - n, "; CD-ROM driver: %s",
					  PrefsFindBool("nocdrom") ? "off (setting nocdrom)" : "on");
	for (int i = 0; !PrefsFindBool("nocdrom") && (s = PrefsFindString("cdrom", i)) != NULL && n < sizeof(prof_disks_desc); i++)
		n += snprintf(prof_disks_desc + n, sizeof(prof_disks_desc) - n, "%s%s", i ? ", " : ", drives ", s);
}
int32 prof_set_jitthreshold;
double prof_test_secs = 0;		// env SSS_PROFILE_SECONDS: write the report and quit then (tests)
// Counters at boot end / at quit: blocks compiled, invalidations, frames,
// whole-cache drops, bytes asked to invalidate
enum { PC_BLOCKS, PC_INVAL, PC_FRAMES, PC_FULL, PC_BYTES, PC_DISPATCH,
	   PC_DISK_R, PC_DISK_W, PC_EXTFS_R, PC_EXTFS_W,				// disk, host folder: KB
	   PC_IDLE_CALLS, PC_IDLE_SLEEPS, PC_IDLE_ENDS, PC_IDLE_STALE,		// SynchIdleTime
	   PC_NET_IN, PC_NET_OUT, PC_NETP_IN, PC_NETP_OUT,				// network: KB, packets
	   PC_CPU_ALL, PC_CPU_EMU, PC_DRAW,		// processor time (ms): program, emulator thread, drawing
	   PC_MHZ, PC_TEMP,						// at that moment (Linux): fastest core MHz, hottest C
	   PC_GAPS, PC_GAPMS,					// work gaps between idle calls (> 2 ms), their total ms
	   PC_CLK_SUM, PC_CLK_N,				// measured speed of the emulator's core (MHz samples)
	   PC_MIGR, PC_CSW,						// Linux: emulator thread moved to another core, waits
	   PC_LAT_N, PC_LAT_T, PC_ANS_N, PC_ANS_T, PC_NET_N, PC_NET_T,	// network timing (10 us)
	   PC_IDLE_NAPS,						// 0.1.57: idle calls that napped
	   PC_RAVE,								// r81: pictures drawn by our 3D engine
	   PC_LEVELS,							// r84: how bright they were, added up
	   PC_N };
uint32 prof_counts0[PC_N], prof_counts1[PC_N];
// Fastest second of disk / host folder transfer, bytes (a short copy fits in one)
uint64 prof_io_max[4];

// Host measurements (0.1.14): is the emulator thread getting a whole core,
// what does drawing cost it, how fast and hot is the processor (a hot Mac
// Pro 2013 lowers its clock). Thread set by prof_start (emulator's thread)
#ifdef _WIN32
static HANDLE prof_emu_handle;
static uint32 ms_of(const FILETIME &k, const FILETIME &u)
{
	return (uint32)(((((uint64)k.dwHighDateTime << 32) | k.dwLowDateTime)
					 + (((uint64)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 10000);
}
#else
static pthread_t prof_emu_thread;
#endif
static bool prof_emu_known;

static uint32 prof_cpu_all_ms(void)
{
#ifdef _WIN32
	FILETIME a, b, k, u;
	return GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u) ? ms_of(k, u) : 0;
#else
	struct rusage ru;
	if (getrusage(RUSAGE_SELF, &ru) != 0)
		return 0;
	return (uint32)((ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000
					+ (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000);
#endif
}

static uint32 prof_cpu_emu_ms(void)
{
	if (!prof_emu_known)
		return 0;
#if defined(_WIN32)
	FILETIME a, b, k, u;
	return GetThreadTimes(prof_emu_handle, &a, &b, &k, &u) ? ms_of(k, u) : 0;
#elif defined(__APPLE__)
	thread_basic_info_data_t info;
	mach_msg_type_number_t n = THREAD_BASIC_INFO_COUNT;
	if (thread_info(pthread_mach_thread_np(prof_emu_thread), THREAD_BASIC_INFO, (thread_info_t)&info, &n) != KERN_SUCCESS)
		return 0;
	return (uint32)((info.user_time.seconds + info.system_time.seconds) * 1000
					+ (info.user_time.microseconds + info.system_time.microseconds) / 1000);
#elif defined(__HAIKU__)
	thread_info info;
	if (get_thread_info(get_pthread_thread_id(prof_emu_thread), &info) != B_OK)
		return 0;
	return (uint32)((info.user_time + info.kernel_time) / 1000);
#else
	clockid_t cid;
	struct timespec ts;
	if (pthread_getcpuclockid(prof_emu_thread, &cid) != 0 || clock_gettime(cid, &ts) != 0)
		return 0;
	return (uint32)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}

#if defined(__linux__)
static long prof_read_long(const char *path)
{
	FILE *f = fopen(path, "r");
	long v = -1;
	if (f) {
		if (fscanf(f, "%ld", &v) != 1)
			v = -1;
		fclose(f);
	}
	return v;
}
#endif

// Fastest core's clock now, MHz (0: unknown)
static uint32 prof_mhz(void)
{
	long best = 0;
#if defined(__linux__)
	char path[96];
	for (int i = 0; i < 512; i++) {
		snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", i);
		const long v = prof_read_long(path);
		if (v < 0 && i > 0)
			break;
		if (v > best)
			best = v;
	}
#endif
	return (uint32)(best / 1000);
}

// Hottest processor sensor now, degrees C (0: unknown)
static uint32 prof_temp(void)
{
	long best = 0;
#if defined(__linux__)
	char path[96], name[32];
	for (int h = 0; h < 32; h++) {
		snprintf(path, sizeof(path), "/sys/class/hwmon/hwmon%d/name", h);
		FILE *f = fopen(path, "r");
		if (!f)
			continue;
		const bool ok = fgets(name, sizeof(name), f) && (!strncmp(name, "coretemp", 8) || !strncmp(name, "k10temp", 7)
					 || !strncmp(name, "cpu_thermal", 11));		// (the last: Raspberry Pi)
		fclose(f);
		for (int t = 1; ok && t < 64; t++) {
			snprintf(path, sizeof(path), "/sys/class/hwmon/hwmon%d/temp%d_input", h, t);
			const long v = prof_read_long(path);
			if (v > best)
				best = v;
		}
	}
#endif
	return (uint32)(best / 1000);
}

// Measured speed of the core that runs the emulator (0.1.16): a chain of
// 100,000 dependent one-cycle steps (adds and xors; 0.1.17: 4 per loop turn,
// as Ivy Bridge needed 2 cycles per turn of a 1-step loop), so the result is
// close to the clock in MHz, best of 3, every ~0.5 s from the
// emulator thread itself (HandleInterrupt). A busy core held at a low clock
// (power policy) shows here, whatever the operating system reports.
static uint32 prof_clk_sum, prof_clk_n;
static void prof_clock_sample(void)
{
	double best = 1e12;
	for (int k = 0; k < 3; k++) {
		const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
		uint32 x = 0;
		for (uint32 i = 0; i < 25000; i++) {		// 4 dependent 1-cycle steps per turn:
			x += i;								// the loop overhead runs beside them
			__asm__ volatile("" : "+r"(x));
			x ^= i;
			__asm__ volatile("" : "+r"(x));
			x += 0x9e37;
			__asm__ volatile("" : "+r"(x));
			x ^= 0x79b9;
			__asm__ volatile("" : "+r"(x));
		}
		const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
		if (ns > 0 && ns < best)
			best = ns;
	}
	prof_clk_sum += (uint32)(100000.0 / best * 1000.0);
	prof_clk_n++;
}

#if defined(__linux__)
// Linux: how often the emulator thread moved to another core (each move can
// leave it on a core still at a low clock) and how often it waited
static pid_t prof_emu_tid;
static uint32 prof_proc_value(const char *file, const char *key)
{
	char path[64], line[160];
	snprintf(path, sizeof(path), "/proc/self/task/%d/%s", (int)prof_emu_tid, file);
	FILE *f = fopen(path, "r");
	uint32 v = 0;
	if (f) {
		const size_t kl = strlen(key);
		while (fgets(line, sizeof(line), f))
			if (!strncmp(line, key, kl)) {
				const char *p = strpbrk(line + kl, "0123456789");
				v = p ? (uint32)strtoul(p, NULL, 10) : 0;
				break;
			}
		fclose(f);
	}
	return v;
}
#endif

// This computer's memory that the program holds now and at most (MB), 0.1.57.
// Only pages really used count: Mac RAM that Mac OS never touched costs
// nothing, whatever the RAM size set (lab: 196-200 MB after start-up with 128,
// 256 or 512 MB)
static void prof_host_memory(double *now_mb, double *peak_mb)
{
	*now_mb = *peak_mb = 0;
#if defined(__linux__)
	FILE *f = fopen("/proc/self/status", "r");
	if (f) {
		char line[256];
		while (fgets(line, sizeof(line), f)) {
			unsigned long kb;
			if (sscanf(line, "VmRSS: %lu", &kb) == 1)
				*now_mb = kb / 1024.0;
			else if (sscanf(line, "VmHWM: %lu", &kb) == 1)
				*peak_mb = kb / 1024.0;
		}
		fclose(f);
	}
#elif defined(__APPLE__)
	mach_task_basic_info_data_t ti;
	mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;
	if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&ti, &n) == KERN_SUCCESS) {
		*now_mb = ti.resident_size / 1048576.0;
		*peak_mb = ti.resident_size_max / 1048576.0;
	}
#elif defined(_WIN32)
	typedef struct { DWORD cb, faults; SIZE_T peak_ws, ws, a, b, c, d, e, f; } pmc_t;	// PROCESS_MEMORY_COUNTERS
	typedef BOOL (WINAPI *pmi_t)(HANDLE, pmc_t *, DWORD);
	static pmi_t pmi = (pmi_t)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
	pmc_t c;
	memset(&c, 0, sizeof(c));
	c.cb = sizeof(c);
	if (pmi && pmi(GetCurrentProcess(), &c, sizeof(c))) {
		*now_mb = c.ws / 1048576.0;
		*peak_mb = c.peak_ws / 1048576.0;
	}
#elif defined(__HAIKU__)
	static double peak;							// (Haiku keeps none: the most seen from here)
	area_info a;
	ssize_t next = 0;
	while (get_next_area_info(B_CURRENT_TEAM, &next, &a) == B_OK)
		*now_mb += a.ram_size / 1048576.0;
	*peak_mb = peak = *now_mb > peak ? *now_mb : peak;
#endif
}

// Linux: clock policy, which can make the same machine 1.5x slower
static std::string prof_host_cpu(void)
{
	std::string r;
#if defined(__linux__)
	char buf[64] = "";
	FILE *f = fopen("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", "r");
	if (f) {
		if (fgets(buf, sizeof(buf), f)) {
			buf[strcspn(buf, "\n")] = 0;
			r = std::string("governor ") + buf;
		}
		fclose(f);
	}
	const long nt = prof_read_long("/sys/devices/system/cpu/intel_pstate/no_turbo");
	const long bo = prof_read_long("/sys/devices/system/cpu/cpufreq/boost");
	if (nt >= 0 || bo >= 0)
		r += std::string(r.empty() ? "" : ", ") + "turbo " + ((nt == 1 || bo == 0) ? "off" : "on");
	const long mx = prof_read_long("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq");
	if (mx > 0) {
		snprintf(buf, sizeof(buf), "%s%ld MHz max", r.empty() ? "" : ", ", mx / 1000);
		r += buf;
	}
#endif
	return r;
}

void prof_counts(uint32 *c)
{
	for (int i = 0; i < PC_N; i++)
		c[i] = 0;
#if PPC_ENABLE_JIT
	c[PC_BLOCKS] = ppc_jit_blocks;
	c[PC_INVAL] = ppc_jit_flushes;
	c[PC_FULL] = ppc_jit_full;
	c[PC_BYTES] = ppc_jit_inval_bytes;
	c[PC_DISPATCH] = ppc_jit_dispatches;
#endif
#ifdef USE_SDL_VIDEO
	c[PC_FRAMES] = prof_frames;
#endif
	c[PC_DISK_R] = (uint32)(disk_bytes_read >> 10);
	c[PC_DISK_W] = (uint32)(disk_bytes_written >> 10);
	c[PC_EXTFS_R] = (uint32)(extfs_bytes_read >> 10);
	c[PC_EXTFS_W] = (uint32)(extfs_bytes_written >> 10);
	c[PC_IDLE_CALLS] = idle_calls;
	c[PC_IDLE_SLEEPS] = idle_sleeps;
	c[PC_IDLE_ENDS] = idle_ends;
	c[PC_IDLE_STALE] = idle_stale;
	c[PC_IDLE_NAPS] = idle_naps;
	c[PC_RAVE] = RaveFrames();
	c[PC_LEVELS] = RaveLevels();
	c[PC_NET_IN] = (uint32)(ether_bytes_in >> 10);
	c[PC_NET_OUT] = (uint32)(ether_bytes_out >> 10);
	c[PC_NETP_IN] = ether_packets_in;
	c[PC_NETP_OUT] = ether_packets_out;
	c[PC_CPU_ALL] = prof_cpu_all_ms();
	c[PC_CPU_EMU] = prof_cpu_emu_ms();
	c[PC_DRAW] = (uint32)(prof_present_us / 1000);
	c[PC_MHZ] = prof_mhz();
	c[PC_TEMP] = prof_temp();
	c[PC_GAPS] = idle_gaps;
	c[PC_GAPMS] = (uint32)(idle_gap_us / 1000);
	c[PC_CLK_SUM] = prof_clk_sum;
	c[PC_CLK_N] = prof_clk_n;
#if defined(__linux__)
	c[PC_MIGR] = prof_emu_tid ? prof_proc_value("sched", "se.nr_migrations") : 0;
	c[PC_CSW] = prof_emu_tid ? prof_proc_value("status", "voluntary_ctxt_switches") : 0;
#else
	c[PC_MIGR] = c[PC_CSW] = 0;
#endif
	c[PC_LAT_N] = ether_lat_n;
	c[PC_LAT_T] = (uint32)(ether_lat_us / 10);
	c[PC_ANS_N] = ether_ans_n;
	c[PC_ANS_T] = (uint32)(ether_ans_us / 10);
	c[PC_NET_N] = ether_net_n;
	c[PC_NET_T] = (uint32)(ether_net_us / 10);
}

inline bool prof_mapped(uint32 a)
{
	return (a - RAMBase) < RAMSize - 4 || (a - ROMBase) < ROM_AREA_SIZE - 4;
}

// 1 FPU, 2 AltiVec, 0 other; | 4 if it ends a block (branch)
int prof_kind(uint32 op)
{
	const uint32 p = op >> 26, xo = (op >> 1) & 0x3ff;
	int k = 0;
	if (p == 59 || p == 63 || (p >= 48 && p <= 55))
		k = 1;
	else if (p == 4)
		k = 2;
	else if (p == 31) {
		switch (xo) {
		case 535: case 567: case 599: case 631: case 663: case 695: case 727: case 759: case 983:
			k = 1; break;		// FP loads/stores, indexed
		case 6: case 38: case 7: case 39: case 71: case 103: case 359: case 135: case 167:
		case 199: case 231: case 487: case 342: case 374: case 822:
			k = 2; break;		// AltiVec loads/stores, lvsl/lvsr, dst/dss
		}
	}
	if (p == 16 || p == 17 || p == 18 || (p == 19 && (xo == 16 || xo == 528 || xo == 50)))
		k |= 4;
	return k;
}

void prof_add(prof_tally *t, int cat, uint32 key, double fpu, double vec, double insns, int where68, uint32 nat)
{
	t->n[cat]++;
	switch (cat) {
	case P_HOST: t->host[key]++; break;
	case P_68K:
		t->m68[where68 & 3]++;
		if (where68 == 0) {				// the 68k pc (r24) is exact only in the interpretive emulator
			t->hot68[key & ~0xffu]++;
			t->hot68fine[key & ~0xfu]++;
		}
		if (where68 == 3)
			t->m68nat[nat & ~0xffu]++;
		break;
	case P_PPC:  t->hotppc[key & ~0xffu]++; t->fpu += fpu; t->vec += vec; t->insns += insns; break;
	}
}

// Hang watch: a stretch of 20 s or more in which Mac OS made no idle call
// while the processor worked: long work without a pause (a big copy), or a
// program or driver stuck in a loop (the pointer moves, clicks do nothing).
// The longest stretch is kept: one snapshot 20 s in, then where the
// processor was every 10 s (same place = stuck in a loop). Snapshot:
// PowerPC: registers, code around pc and lr, name of the function after
// each (traceback table: a zero word ends the code, then a 16-bit length
// and the name); 68k (Mac OS's 68k emulator: 68k pc = r24, a7 = r1):
// code around the 68k pc, its MacsBug name (after rts/jmp (a0): a byte
// 0x80 + length, then the name), and the 68k stack (return addresses).
// The code bytes are Apple's or the program's: never publish them.
struct prof_hang_t {
	double start, end, snap_t;			// stretch (s), snapshot time
	bool m68k;							// snapshot taken in 68k mode
	uint32 pc, lr, ctr, r1, r3, r4, pc68;
	uint32 code[2][16];					// 64 bytes around pc and lr
	char name[2][48];
	int ntrail;							// every 10 s after the snapshot
	uint32 trail_pc[12], trail_lr[12];	// 68k mode: 68k pc, 0
	// 0.1.17: what a stuck program waits for. 68k: A0 and the 48 bytes it
	// points to (a parameter block: ioTrap at +6, ioResult at +16, a sync
	// I/O waits while ioResult > 0; ioRefNum +24, ioReqCount +36, ioActCount
	// +40); network: how long the reception thread has waited for Mac OS to
	// take packets, and slirp's TCP connections
	uint32 a0, pb[12];
	double net_wait;
	uint32 sl_conns, sl_to_mac, sl_mac_wnd, sl_to_host;
	uint32 sl_connecting;						// 0.1.18: waiting for the server
	double last_in, last_out;					// s since the last packet each way (-1: none)
	// 0.1.24: processor time of the emulator thread over the stretch. Little
	// = Mac OS was paused, not stuck: the thread waited (macOS: the Settings
	// window is modal on the emulator's thread, as are a menu held open and a
	// window being moved; or the computer slept)
	uint32 cpu_start_ms, cpu_end_ms;
};
static prof_hang_t prof_hang, prof_hang_cur;	// longest, current
// 0.1.29: freeze watch. No clock tick reached Mac OS for 10 s: frozen (or,
// on macOS, its thread held by a menu or window kept open). The first one
// is kept, and the profile written at once (a force quit loses the rest).
struct prof_freeze_t {
	double from, seen, cpu;						// stretch start, seen at, emulator % of a core
	prof_hang_t h;								// registers and code, as the hang watch
	int32 nest;									// Mac OS's interrupts-off count
	uint32 mode, kflags, kmask, iflags, kdepth, where, host_op, held;
	double irq_t;
	uint32 irq_pc, irq_lr, irq_68k;
	// 0.1.32: what the next freeze needs to say why (M4, 8 Dec: a 68k loop
	// waited for a disk read with, probably, its interrupts off)
	uint32 gpr[32], cr;							// 68k: d0-d7 = r8-r15, a0-a6 = r16-r22, a7 = r1, SR high byte = r25
	uint32 pend68;								// level-1 interrupt waiting in the 68k emulator (0xffff: unknown)
	uint32 fsbusy, fsqhead, fsq_trap, fsq_result, fsq_refnum;	// File Manager: busy, first queued call
	uint32 vblflags, dtqflags;					// VBL and deferred task queues (0x4000: running now)
	char app[32];								// current application
	uint32 adump[7][12];						// 48 bytes at a0-a6
};
static prof_freeze_t prof_freeze;
static uint32 prof_freeze_count;
static bool prof_freeze_on;
static bool prof_write_due;						// write the profile now (profiler thread)
static double prof_last_write;					// time of the last write (s)
static uint32 prof_hang_count;					// stretches seen

static bool prof_mac_ok(uint32 a, uint32 len)
{
	return (a - RAMBase) < RAMSize && RAMSize - (a - RAMBase) >= len
		|| (a - ROMBase) < ROM_AREA_SIZE && ROM_AREA_SIZE - (a - ROMBase) >= len;
}

// Characters of a routine name (MacsBug symbol, traceback table): letters,
// digits, _ % . and for C++ : < > ~; the first one a letter, _ or . (0.1.19:
// stricter, fewer false names when code bytes happen to look like text)
static bool prof_name_char(uint8 ch, bool first)
{
	const bool letter = (ch | 0x20) >= 'a' && (ch | 0x20) <= 'z';
	if (first)
		return letter || ch == '_' || ch == '.';
	return letter || (ch >= '0' && ch <= '9') || ch == '_' || ch == '%' || ch == '.' ||
		   ch == ':' || ch == '<' || ch == '>' || ch == '~';
}

static void prof_find_name(uint32 a, char *out)
{
	out[0] = 0;
	a &= ~3u;
	for (uint32 p = a; p - a < 16384 && prof_mac_ok(p, 136); p += 4) {
		if (ReadMacInt32(p) != 0)
			continue;
		for (uint32 q = p + 4; q < p + 128; q += 2) {	// name length + name
			const uint32 len = ReadMacInt16(q);
			if (len < 3 || len > 46)
				continue;
			bool ok = true;
			for (uint32 k = 0; k < len && ok; k++)
				ok = prof_name_char(ReadMacInt8(q + 2 + k), k == 0);
			if (ok) {
				for (uint32 k = 0; k < len; k++)
					out[k] = ReadMacInt8(q + 2 + k);
				out[len] = 0;
				return;
			}
		}
	}
}

static void prof_find_name68(uint32 a, char *out)
{
	out[0] = 0;
	a &= ~1u;
	for (uint32 p = a; p - a < 16384 && prof_mac_ok(p, 40); p += 2) {
		const uint32 op = ReadMacInt16(p);
		uint32 q = p + 2;
		if (op == 0x4e74)						// rtd #n
			q += 2;
		else if (op != 0x4e75 && op != 0x4ed0)	// rts, jmp (a0)
			continue;
		const uint32 len = ReadMacInt8(q) - 0x80;
		if (len < 2 || len > 31)
			continue;
		bool ok = true;
		for (uint32 k = 0; k < len && ok; k++)
			ok = prof_name_char(ReadMacInt8(q + 1 + k), k == 0);
		if (ok) {
			for (uint32 k = 0; k < len; k++)
				out[k] = ReadMacInt8(q + 1 + k);
			out[len] = 0;
			return;
		}
	}
}

static void prof_hang_snapshot(prof_hang_t &h, sheepshaver_cpu *c, double t)
{
	h.snap_t = t;
	h.m68k = ReadMacInt32(XLM_RUN_MODE) == MODE_68K;
	h.pc = c->prof_pc();
	h.lr = c->prof_lr();
	h.ctr = c->prof_ctr();
	h.r1 = c->prof_gpr(1);
	h.r3 = c->prof_gpr(3);
	h.r4 = c->prof_gpr(4);
	h.pc68 = c->prof_gpr(24);
	h.ntrail = 0;
	const uint32 at[2] = { h.m68k ? (h.pc68 & ~1u) - 16 : (h.pc & ~3u) - 16,
						   h.m68k ? c->prof_gpr(1) & ~1u : (h.lr & ~3u) - 16 };	// 68k a7 is r1 (was r23 until 0.1.20)
	for (int k = 0; k < 2; k++)
		for (int i = 0; i < 16; i++)
			h.code[k][i] = prof_mac_ok(at[k], 64) ? ReadMacInt32(at[k] + 4 * i) : 0;
	h.a0 = c->prof_gpr(16);
	for (int i = 0; i < 12; i++)
		h.pb[i] = h.m68k && prof_mac_ok(h.a0 & ~1u, 48) ? ReadMacInt32((h.a0 & ~1u) + 4 * i) : 0;
	const uint64 ws = ether_ack_wait_since;
	h.net_wait = ws ? (GetTicks_usec() - ws) / 1e6 : 0;
	h.sl_conns = ether_sl_conns;
	h.sl_to_mac = ether_sl_to_mac;
	h.sl_mac_wnd = ether_sl_mac_wnd;
	h.sl_to_host = ether_sl_to_host;
	h.sl_connecting = ether_sl_connecting;
	const uint64 now = GetTicks_usec(), li = ether_last_in_us, lo = ether_last_out_us;
	h.last_in = li ? (now - li) / 1e6 : -1;
	h.last_out = lo ? (now - lo) / 1e6 : -1;
	if (h.m68k) {
		prof_find_name68(h.pc68, h.name[0]);
		h.name[1][0] = 0;
	} else {
		prof_find_name(h.pc, h.name[0]);
		prof_find_name(h.lr, h.name[1]);
	}
}

static void prof_freeze_snap(sheepshaver_cpu *c, double from, double t, double cpu)
{
	prof_freeze_t &z = prof_freeze;
	z.from = from;
	z.seen = t;
	z.cpu = cpu;
	prof_hang_snapshot(z.h, c, t);
	z.nest = (int32)ReadMacInt32(XLM_IRQ_NEST);
	z.mode = ReadMacInt32(XLM_RUN_MODE);
	z.kflags = ReadMacInt32(KERNEL_DATA_BASE + 0x660);
	z.kmask = ReadMacInt32(KERNEL_DATA_BASE + 0x664);
	z.iflags = InterruptFlags;
	z.kdepth = irq_kernel_depth;
	z.where = prof_where;
	z.host_op = prof_host_op;
	z.held = irq_held_count;
	z.irq_t = irq_cur_t;
	z.irq_pc = irq_cur_pc;
	z.irq_lr = irq_cur_lr;
	z.irq_68k = irq_cur_68k;
	for (int i = 0; i < 32; i++)
		z.gpr[i] = c->prof_gpr(i);
	z.cr = c->get_cr();
	const uint32 pp = ReadMacInt32(KERNEL_DATA_BASE + 0x67c);	// the word HandleInterrupt sets to 1
	z.pend68 = (pp - KERNEL_DATA_BASE) < 0x2000 - 2 || prof_mac_ok(pp, 2) ? ReadMacInt16(pp) : 0xffff;
	z.fsbusy = ReadMacInt16(0x360);				// FSBusy
	z.fsqhead = ReadMacInt32(0x362);				// FSQHdr.qHead
	z.fsq_trap = z.fsq_result = z.fsq_refnum = 0;
	if (prof_mac_ok(z.fsqhead, 32)) {
		z.fsq_trap = ReadMacInt16(z.fsqhead + 6);
		z.fsq_result = ReadMacInt16(z.fsqhead + 16);
		z.fsq_refnum = ReadMacInt16(z.fsqhead + 24);
	}
	z.vblflags = ReadMacInt16(0x160);				// VBLQueue.qFlags
	z.dtqflags = ReadMacInt16(0xd92);				// DTQueue.qFlags
	cur_app_name(z.app);
	for (int r = 0; r < 7; r++) {
		const uint32 a = z.gpr[16 + r] & ~1u;
		for (int i = 0; i < 12; i++)
			z.adump[r][i] = prof_mac_ok(a, 48) ? ReadMacInt32(a + 4 * i) : 0;
	}
}

// QuickDraw's blits and fills (gfxaccel.cpp, 0.1.30): how many Mac OS handed
// to us, how many we did natively, and what the others were (Alex: "native
// CopyBits"; this decides which of them to do next)

static const char *qd_mode_name(int m)
{
	static const char *const low[16] = { "srcCopy", "srcOr", "srcXor", "srcBic", "notSrcCopy", "notSrcOr",
		"notSrcXor", "notSrcBic", "patCopy", "patOr", "patXor", "patBic", "notPatCopy", "notPatOr",
		"notPatXor", "notPatBic" };
	static const char *const arith[8] = { "blend", "addPin", "addOver", "subPin", "transparent", "addMax",
		"subOver", "addMin" };
	static char other[16];
	if (m < 16)
		return low[m];
	if (m >= 32 && m < 40)
		return arith[m - 32];
	if (m == 49)
		return "grayishTextOr";
	if (m == 50)
		return "hilite";
	snprintf(other, sizeof(other), m == 63 ? "mode 63+" : "mode %d", m);
	return other;
}

// "srcOr 1234, transparent 56": the 4 most frequent transfer modes
static std::string qd_top_modes(const uint32 *n)
{
	std::string out;
	bool used[64] = { false };
	for (int k = 0; k < 4; k++) {
		int best = -1;
		for (int m = 0; m < 64; m++)
			if (!used[m] && n[m] && (best < 0 || n[m] > n[best]))
				best = m;
		if (best < 0)
			break;
		used[best] = true;
		char b[48];
		snprintf(b, sizeof(b), "%s%s %u", out.empty() ? "" : ", ", qd_mode_name(best), n[best]);
		out += b;
	}
	return out;
}

static void prof_quickdraw(FILE *f)
{
	const uint32 bc = nqd_blit_calls, bn = nqd_blit_native, fc = nqd_fill_calls, fn = nqd_fill_native;
	if (!bc && !fc) {
		fprintf(f, "QuickDraw: no blits or fills handed to us (setting gfxaccel %s)\n",
				PrefsFindBool("gfxaccel") ? "on: none drawn yet" : "off");
		return;
	}
	fprintf(f, "QuickDraw (gfxaccel): blits %u handed to us, %.0f %% done natively (%.0f MB); fills %u, %.0f %% natively (%.0f MB)\n",
			bc, bc ? 100.0 * bn / bc : 0.0, nqd_blit_native_bytes / 1e6, fc, fc ? 100.0 * fn / fc : 0.0,
			nqd_fill_native_bytes / 1e6);
	if (bc > bn)
		fprintf(f, "      blits left to QuickDraw: mask or region %u, depth %u, directions %u, not srcCopy %u, other %u;"
				   " modes: %s\n", nqd_blit_refused[0], nqd_blit_refused[1], nqd_blit_refused[2], nqd_blit_refused[3],
				nqd_blit_refused[4], qd_top_modes(nqd_blit_refused_mode).c_str());
	if (fc > fn)
		fprintf(f, "      fills left to QuickDraw: flag %u, depth %u, mode %u; modes: %s\n",
				nqd_fill_refused[0], nqd_fill_refused[1], nqd_fill_refused[2], qd_top_modes(nqd_fill_refused_mode).c_str());
	{
		uint32 left = 0;
		for (int i = 0; i < 8; i++)
			left += nqd_stretch_left[i];
		if (nqd_stretch_native || left)
			fprintf(f, "      CopyBits stretched by a whole factor (gfxstretch): %u done natively (%llu MB; %u partly hidden), %u left to QuickDraw\n"
					   "      (mask or mode %u, not two 32-bit pixel maps %u, not the current port %u, port's colours %u,\n"
					   "      clipping %u, pointer shown there %u, memory %u, other %u)\n",
					nqd_stretch_native, (unsigned long long)(nqd_stretch_bytes >> 20), nqd_stretch_clipped, left,
					nqd_stretch_left[0], nqd_stretch_left[1], nqd_stretch_left[2], nqd_stretch_left[3],
					nqd_stretch_left[4], nqd_stretch_left[5], nqd_stretch_left[6], nqd_stretch_left[7]);
	}
	if (nqd_other_calls)
		fprintf(f, "      other drawing shown to our hooks (masked blits and fills, lines...), all left to QuickDraw: %u\n",
				nqd_other_calls);
}

// Time Manager tasks: how late they ran after their wake-up time (timer.cpp,
// 0.1.58). GaiaVoyage saw a 1 ms task every 1.261 ms on the M4: this tells
// whether the delay comes from here (timer thread, interrupt delivery)
// Counted from the end of start-up when there was one (start-up masks
// interrupts for long stretches: disks, drivers), so the line shows the
// latency Mac OS's programs get
static uint64 prof_tm0_calls, prof_tm0_sum, prof_tm0_over;
static void prof_tm_boot_mark(void)
{
	prof_tm0_calls = tm_task_calls;
	prof_tm0_sum = tm_late_sum_us;
	prof_tm0_over = tm_late_over_1ms;
	tm_late_max_us = 0;
}

static void prof_time_manager(FILE *f)
{
	const uint64 n = tm_task_calls - prof_tm0_calls;
	if (n == 0)
		return;
	const double secs = prof_boot_end >= 0 ? prof_secs - prof_boot_end : prof_secs;
	fprintf(f, "Time Manager tasks%s: %llu calls (%.0f/s), late by %.0f us on average, at most %.1f ms;"
			" %llu more than 1 ms late\n", prof_boot_end >= 0 ? " after start-up" : "",
			(unsigned long long)n, secs > 0 ? n / secs : 0.0, (tm_late_sum_us - prof_tm0_sum) / (double)n,
			tm_late_max_us / 1000.0, (unsigned long long)(tm_late_over_1ms - prof_tm0_over));
}

static void prof_blockmove(FILE *f)
{
	if (!PrefsFindBool("nativeblockmove")) {
		fprintf(f, "BlockMove from PowerPC code: Mac OS's own (setting nativeblockmove off)\n");
		return;
	}
	fprintf(f, "BlockMove from PowerPC code: %llu calls by the host (%.1f MB), %llu left to Mac OS's routine"
			" (a range outside Mac RAM)\n", (unsigned long long)bm_native_calls, bm_native_bytes / 1e6,
			(unsigned long long)bm_macos_calls);
}

// Mac OS's time zone (PRAM location 0xE4 of Mac OS's PRAM, at NVRAM 0x1300;
// 0xEC = summer-time byte, then
// gmtDelta, signed 24-bit seconds) beside the host's. HFS+ keeps file dates
// in GMT and Mac OS shows them with this delta: each computer has its own
// PRAM file, so a different delta shifts every date (7 Dec, Mojave: all of a
// QuarkXPress document's pictures "Modified", likely this). (0.1.25)
static void prof_time_zone(FILE *f)
{
	// Mac OS's PRAM is at 0x1300 in the NVRAM image (emul_op.cpp XPRAM ops):
	// 0.1.25-0.1.39 read 0xe4.. there, Open Firmware's area, so every computer
	// looked "never set" (Alex, 10 Dec: his Macs are set to Paris)
	const uint8 *pr = XPRAM + 0x1300;
	int32 d = (pr[0xed] << 16) | (pr[0xee] << 8) | pr[0xef];
	if (d & 0x800000)
		d -= 0x1000000;
	const time_t now = time(NULL);
	struct tm lt, gt;						// thread-safe forms (sampler thread)
#ifdef _WIN32
	localtime_s(&lt, &now);
	gmtime_s(&gt, &now);
#else
	localtime_r(&now, &lt);
	gmtime_r(&now, &gt);
#endif
	gt.tm_isdst = lt.tm_isdst;
	const long host = (long)difftime(mktime(&lt), mktime(&gt));	// seconds east of GMT
	const bool never = !(pr[0xe4] | pr[0xe5] | pr[0xe6] | pr[0xe7] | pr[0xe8] | pr[0xe9]
						 | pr[0xea] | pr[0xeb] | pr[0xec] | d);
	fprintf(f, "Mac OS time zone (PRAM): GMT%+03d:%02d%s%s; host now GMT%+03ld:%02ld\n",
			d / 3600, abs(d % 3600) / 60, pr[0xec] ? ", summer-time flag set" : "",
			never ? " (never set on this computer)" : "", host / 3600, labs(host % 3600) / 60);
	if (d != host)
		fprintf(f, "      differs from the host: file dates on HFS+ disks appear %+.1f h off here, so programs that\n"
				   "      compare dates (QuarkXPress picture links...) may see files as modified; set the time\n"
				   "      zone in Mac OS's Date & Time control panel like on the other computers\n", (d - host) / 3600.0);
}

// The PRAM file at this start, and the menu-blink count Mac OS keeps there
// (misc word bits 2-3, Inside Macintosh: OS Utilities 7-29; 0.1.65, issue 10:
// a setting that comes back now and then means Mac OS started with default PRAM)
static void prof_pram(FILE *f)
{
	fprintf(f, "PRAM file: %s; menus blink %d time(s)\n", XPRAMNote[0] ? XPRAMNote : "?",
			(XPRAM[0x130b] >> 2) & 3);
}

static void prof_regs_report(FILE *f, const prof_hang_t &h)
{
	if (h.m68k)
		fprintf(f, "  pc %08x lr %08x ctr %08x r1 %08x r3 %08x r4 %08x (68k pc %08x)\n",
				h.pc, h.lr, h.ctr, h.r1, h.r3, h.r4, h.pc68);
	else
		fprintf(f, "  pc %08x lr %08x ctr %08x r1 %08x r3 %08x r4 %08x\n", h.pc, h.lr, h.ctr, h.r1, h.r3, h.r4);
	fprintf(f, "  function after %s: %s", h.m68k ? "68k pc" : "pc", h.name[0][0] ? h.name[0] : "(no name found)");
	if (!h.m68k)
		fprintf(f, "; after lr: %s", h.name[1][0] ? h.name[1] : "(no name found)");
	fprintf(f, "\n  code from %s - 16 (for diagnosis only, not for publishing):\n", h.m68k ? "68k pc" : "pc");
	for (int i = 0; i < 16; i += 8)
		fprintf(f, "    %08x %08x %08x %08x %08x %08x %08x %08x\n", h.code[0][i], h.code[0][i + 1],
				h.code[0][i + 2], h.code[0][i + 3], h.code[0][i + 4], h.code[0][i + 5], h.code[0][i + 6], h.code[0][i + 7]);
}

static const char *prof_mode_name(uint32 mode)
{
	return mode == MODE_68K ? "68k" : mode == MODE_NATIVE ? "PowerPC" : mode == MODE_EMUL_OP ? "ShapeShiftShaver routine" : "?";
}

static void prof_freeze_report(FILE *f)
{
	if (!prof_freeze_count)
		return;
	const prof_freeze_t &z = prof_freeze;
	fprintf(f, "Freeze watch: Mac OS's clock stopped %u time(s) (no clock tick reached it for 10 s).\n"
			   "  First: from %.0f s, seen at %.0f s. The emulator's thread used %.0f %% of a core meanwhile:\n"
			   "  %s\n", prof_freeze_count, z.from, z.seen, z.cpu,
			z.cpu < 30 ? "it WAITED on the host side (macOS: a menu or window held open; else a lock)"
					   : "Mac OS kept running, without its clock (stuck in a loop)");
	fprintf(f, "  Mac OS's interrupts: %s (off count %d); mode %s; kernel flags %08x %08x;\n"
			   "  interrupts waiting for Mac OS: %08x; interrupts held back so far: %u\n",
			z.nest > 0 ? "OFF" : z.nest < 0 ? "count below zero (out of step)" : "on", z.nest,
			prof_mode_name(z.mode), z.kflags, z.kmask, z.iflags, z.held);
	if (z.kdepth)
		fprintf(f, "  Inside an interrupt ShapeShiftShaver handed Mac OS's kernel at %.1f s (it had stopped\n"
				   "  pc %08x, lr %08x%s): Mac OS never came back from it\n",
				z.irq_t, z.irq_pc, z.irq_lr, z.irq_68k ? ", 68k code" : "");
	if (z.where == PROF_HOST)
		fprintf(f, "  The emulator's thread was in ShapeShiftShaver's routine %s %u\n",
				z.host_op >= PROF_NATIVE_OP ? "NATIVE_OP" : "EMUL_OP",
				z.host_op >= PROF_NATIVE_OP ? z.host_op - PROF_NATIVE_OP : z.host_op);
	else if (z.where == PROF_IDLE)
		fprintf(f, "  The emulator's thread was asleep (Mac OS idle, waiting for an interrupt)\n");
	if (freeze_asked)								// 0.1.32
		fprintf(f, "  ShapeShiftShaver asked what to do %u time(s), first at %.0f s; last answer: %s\n",
				freeze_asked, freeze_asked_t, freeze_answer == 1 ? "Quit" : freeze_answer == 2 ? "Restart Mac OS" : "Wait");
	prof_regs_report(f, z.h);
	const uint32 *g = z.gpr;
	if (z.mode == MODE_68K) {
		const uint32 mask = g[25] & 7, cr1 = (z.cr >> 24) & 0xf;
		fprintf(f, "  68k: interrupt mask %u%s;\n"
				   "      level-1 interrupt waiting in the 68k emulator: %s; DR emulator %s (cr1 %x)\n",
				mask, mask ? " (interrupts OFF: clock, mouse and keyboard cannot come in)" : " (interrupts on)",
				z.pend68 == 0xffff ? "?" : z.pend68 ? "yes" : "no",
				!(cr1 & 1) ? "off" : (cr1 & 4) ? "on and used here" : "on, not used here (interrupt level?)", cr1);
		fprintf(f, "      d0-d7 %08x %08x %08x %08x %08x %08x %08x %08x\n", g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
		fprintf(f, "      a0-a7 %08x %08x %08x %08x %08x %08x %08x %08x\n", g[16], g[17], g[18], g[19], g[20], g[21], g[22], g[1]);
		fprintf(f, "      68k stack (a7): %08x %08x %08x %08x %08x %08x %08x %08x\n"
				   "                      %08x %08x %08x %08x %08x %08x %08x %08x\n",
				z.h.code[1][0], z.h.code[1][1], z.h.code[1][2], z.h.code[1][3], z.h.code[1][4], z.h.code[1][5],
				z.h.code[1][6], z.h.code[1][7], z.h.code[1][8], z.h.code[1][9], z.h.code[1][10], z.h.code[1][11],
				z.h.code[1][12], z.h.code[1][13], z.h.code[1][14], z.h.code[1][15]);
	} else {
		fprintf(f, "  cr %08x\n", z.cr);
		for (int i = 0; i < 32; i += 8)
			fprintf(f, "  r%-2d-r%-2d %08x %08x %08x %08x %08x %08x %08x %08x\n", i, i + 7,
					g[i], g[i + 1], g[i + 2], g[i + 3], g[i + 4], g[i + 5], g[i + 6], g[i + 7]);
	}
	fprintf(f, "  File Manager: %s", z.fsbusy ? "BUSY (a call in progress)" : "idle");
	if (z.fsqhead)
		fprintf(f, "; first queued call: trap %04x, result %d, refNum %d (at %08x)", z.fsq_trap,
				(int16)z.fsq_result, (int16)z.fsq_refnum, z.fsqhead);
	fprintf(f, "\n  VBL tasks running: %s; deferred tasks running: %s (queue flags %04x %04x); program \"%s\"\n",
			z.vblflags & 0x4000 ? "yes" : "no", z.dtqflags & 0x4000 ? "yes" : "no", z.vblflags, z.dtqflags, z.app);
	if (z.mode == MODE_68K) {
		fprintf(f, "  48 bytes at a0-a6 (parameter blocks? for diagnosis only, not for publishing):\n");
		for (int r = 0; r < 7; r++)
			if (prof_mac_ok(g[16 + r] & ~1u, 48))
				fprintf(f, "    a%d %08x: %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n", r, g[16 + r],
						z.adump[r][0], z.adump[r][1], z.adump[r][2], z.adump[r][3], z.adump[r][4], z.adump[r][5],
						z.adump[r][6], z.adump[r][7], z.adump[r][8], z.adump[r][9], z.adump[r][10], z.adump[r][11]);
	}
}

// The last CPU loop events (0.1.41), oldest first
static void prof_loop_report(FILE *f)
{
	const uint32 n = loop_log_n < 32 ? loop_log_n : 32;
	if (!n)
		return;
	fprintf(f, "  last CPU loop events (oldest first; depth = loops open before the event):\n");
	for (uint32 k = loop_log_n - n; k != loop_log_n; k++) {
		const loop_ev_t &e = loop_log[k & 31];
		const char *mode = prof_mode_name(e.mode);
		switch (e.what) {
		case 'R':
			fprintf(f, "    %8.2f s  return instruction at %08x (loop expects %08x), depth %u, mode %s\n",
					e.t, e.a, e.b, e.depth, mode);
			break;
		case 'L':
			fprintf(f, "    %8.2f s  loop left, depth now %u, mode %s\n", e.t, e.depth, mode);
			break;
		case 'T':
			fprintf(f, "    %8.2f s  OUTERMOST loop returned, pc %08x r1 %08x, depth %u, mode %s\n",
					e.t, e.a, e.r1, e.depth, mode);
			break;
		default:
			fprintf(f, "    %8.2f s  enter %s: entry %08x, return point %08x, r1 %08x, depth %u, mode %s\n", e.t,
					e.what == 'I' ? "interrupt" : e.what == '6' ? "68k routine" : e.what == 'M' ? "Mac OS routine" : "PowerPC routine",
					e.a, e.b, e.r1, e.depth, mode);
			break;
		}
	}
}

// How Mac OS stopped (0.1.29): its kernel's SystemCrash, or a jump into
// ShapeShiftShaver's return instruction outside any call
static void prof_mac_stop_report(FILE *f)
{
	const mac_stop_t &m = mac_stop;
	if (!m.kind)
		return;
	if (m.kind == 1)
		fprintf(f, "Mac OS crashed at %.0f s: its kernel stopped it (SystemCrash: one of its checks failed),\n"
				   "  return address %08x (the check is just before it)\n", m.t, m.lr);
	else
		fprintf(f, "Mac OS crashed at %.0f s: it ran into ShapeShiftShaver's return instruction outside any\n"
				   "  call (a jump gone wrong); the emulator's main loop would have ended without a word\n", m.t);
	fprintf(f, "  pc %08x lr %08x ctr %08x cr %08x r1 %08x r6 %08x r7 %08x r24 (68k pc) %08x\n"
			   "  mode %s, interrupts-off count %d, kernel flags %08x %08x, calls open %u, interrupts open %u\n",
			m.pc, m.lr, m.ctr, m.cr, m.r1, m.r6, m.r7, m.r24, prof_mode_name(m.mode), (int32)m.nest,
			m.kflags, m.kmask, m.depth, m.kdepth);
	if (m.irq_t > 0 || m.irq_pc)
		fprintf(f, "  latest interrupt through the kernel: at %.1f s, it stopped pc %08x lr %08x%s\n",
				m.irq_t, m.irq_pc, m.irq_lr, m.irq_68k ? " (68k code)" : "");
	char nm[48];
	if (m.mode == MODE_68K && !(m.kind == 1 && m.kdepth))
		prof_find_name68(m.at + 16, nm);
	else
		prof_find_name(m.at + 16, nm);
	fprintf(f, "  code from %08x%s%s%s (for diagnosis only, not for publishing):\n", m.at,
			nm[0] ? ", function " : "", nm, "");
	for (int i = 0; i < 16; i += 8)
		fprintf(f, "    %08x %08x %08x %08x %08x %08x %08x %08x\n", m.code[i], m.code[i + 1], m.code[i + 2],
				m.code[i + 3], m.code[i + 4], m.code[i + 5], m.code[i + 6], m.code[i + 7]);
	if (m.kind == 2)
		prof_loop_report(f);
}

static void prof_hang_report(FILE *f)
{
	if (prof_hang_count == 0)
		return;
	if (prof_hang_cur.end - prof_hang_cur.start > prof_hang.end - prof_hang.start)
		prof_hang = prof_hang_cur;			// still running at the end
	const prof_hang_t &h = prof_hang;
	fprintf(f, "Hang watch: %u stretch(es) of 20 s or more with no idle call\n"
			   "  (long work without a pause, or a program or driver stuck in a loop: then the\n"
			   "  pointer still moves but clicks do nothing; or Mac OS paused).\n"
			   "  Longest: from %.0f s to %.0f s. Snapshot at %.0f s, %s mode:\n",
			prof_hang_count, h.start, h.end, h.snap_t, h.m68k ? "68k" : "PowerPC");
	if (prof_emu_known && h.end - h.start > 0) {	// busy loop or a wait?
		const double busy = (h.cpu_end_ms - h.cpu_start_ms) / (10.0 * (h.end - h.start));
		if (busy < 30)
			fprintf(f, "  The emulator used only %.0f %% of a core then: Mac OS was PAUSED, not stuck\n"
					   "  (macOS: the Settings window, a menu held open or the window being moved stop\n"
					   "  Mac OS until they close; or the computer slept).\n", busy);
		else
			fprintf(f, "  The emulator used %.0f %% of a core then: Mac OS kept working.\n", busy);
	}
	fprintf(f, "  pc %08x lr %08x ctr %08x r1 %08x r3 %08x r4 %08x (68k pc %08x)\n",
			h.pc, h.lr, h.ctr, h.r1, h.r3, h.r4, h.pc68);
	const char *what[2][2] = { { "pc", "lr" }, { "68k pc", "68k stack (a7)" } };
	for (int k = 0; k < 2; k++) {
		if (!h.m68k || k == 0)
			fprintf(f, "  function after %s: %s\n", what[h.m68k][k], h.name[k][0] ? h.name[k] : "(no name found)");
		if (k == 1 && h.m68k)
			fprintf(f, "  words at %s:", what[1][1]);
		else
			fprintf(f, "  code from %s - 16:", what[h.m68k][k]);
		for (int i = 0; i < 16; i++)
			fprintf(f, "%s%08x", i % 8 ? " " : "\n    ", h.code[k][i]);
		fprintf(f, "\n");
	}
	if (h.m68k)
		fprintf(f, "  a0 %08x, 48 bytes there (if a parameter block: ioTrap +6, ioResult +16,\n"
				   "  ioRefNum +24, ioReqCount +36, ioActCount +40):\n"
				   "    %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n",
				h.a0, h.pb[0], h.pb[1], h.pb[2], h.pb[3], h.pb[4], h.pb[5], h.pb[6], h.pb[7],
				h.pb[8], h.pb[9], h.pb[10], h.pb[11]);
	const char *nw = h.net_wait > 0 ? "packets had waited for Mac OS to take them" : "no packet waiting for Mac OS";
	if (h.sl_conns)
		fprintf(f, "  network then: %s; slirp: %u TCP connection(s), %u still waiting for\n"
				   "    the server to answer, %u bytes waiting to go to Mac OS, smallest window Mac OS\n"
				   "    offered %u bytes (0 = it stopped reading), %u bytes waiting to go out\n",
				nw, h.sl_conns, h.sl_connecting, h.sl_to_mac, h.sl_mac_wnd, h.sl_to_host);
	else
		fprintf(f, "  network then: %s; no TCP connection open in slirp\n", nw);
	if (h.last_in >= 0 || h.last_out >= 0) {
		char a[32] = "never", b[32] = "never";
		if (h.last_in >= 0)
			snprintf(a, sizeof(a), "%.1f s before", h.last_in);
		if (h.last_out >= 0)
			snprintf(b, sizeof(b), "%.1f s before", h.last_out);
		fprintf(f, "    last packet from the network: %s; last packet Mac OS sent: %s\n", a, b);
	}
	if (h.net_wait > 0)
		fprintf(f, "    (for %.1f s)\n", h.net_wait);
	if (h.ntrail) {
		fprintf(f, "  then every 10 s, pc/lr (68k: 68k pc):");
		for (int i = 0; i < h.ntrail; i++) {
			if (h.trail_lr[i])
				fprintf(f, "%s%08x/%08x", i % 4 ? "  " : "\n    ", h.trail_pc[i], h.trail_lr[i]);
			else
				fprintf(f, "%s68k %08x", i % 4 ? "  " : "\n    ", h.trail_pc[i]);
		}
		fprintf(f, "\n");
	}
}

// End of a 10 s slice: keep its hottest 68k and PowerPC blocks
static void prof_slice_close(size_t slice, bool clear = true)
{
	if (prof_slice_top->size() < 4 * (slice + 1))
		prof_slice_top->resize(4 * (slice + 1), 0);
	for (int k = 0; k < 2; k++) {
		uint32 best = 0, n = 0;
		for (auto &e : *prof_slice_hot[k])
			if (e.second > n) { best = e.first; n = e.second; }
		(*prof_slice_top)[4 * slice + 2 * k] = best;
		(*prof_slice_top)[4 * slice + 2 * k + 1] = n;
		if (clear)							// a profile written mid-slice keeps counting
			prof_slice_hot[k]->clear();
	}
}

// Start-up timeline: counters at the start of half-second b (or its end)
static void boot_tl_mark(int b)
{
	boot_tl->disk_kb[b] = (uint32)(disk_bytes_read >> 10);
#if PPC_ENABLE_JIT
	boot_tl->blocks[b] = ppc_jit_blocks;
#else
	boot_tl->blocks[b] = 0;
#endif
}

static void boot_tl_close(int b)
{
	for (int k = 0; k < 2; k++) {
		uint32 best = 0, n = 0;
		for (auto &e : *boot_tl_hot[k])
			if (e.second > n) { best = e.first; n = e.second; }
		boot_tl->top[b][2 * k] = best;
		boot_tl->top[b][2 * k + 1] = n;
		boot_tl_hot[k]->clear();
	}
	boot_tl_mark(b + 1);
}

// One sample (sampler thread)
static void boot_tl_sample(double t, int cat, uint32 key, int where68, int weight)
{
	boot_tl_t &bt = *boot_tl;
	if (bt.done)
		return;
	if (bt.end_t < 0 && idle_calls)
		bt.end_t = t + 2;						// desktop ready: 2 s more, then stop
	const int b = (int)(t * 2);
	if (b >= BT_N || (bt.end_t >= 0 && t > bt.end_t)) {
		if (bt.last >= 0)
			boot_tl_close(bt.last);
		bt.done = true;
		return;
	}
	while (bt.last < b) {
		if (bt.last >= 0)
			boot_tl_close(bt.last);
		else
			boot_tl_mark(0);
		bt.last++;
	}
	bt.cat[b][cat] += weight;
	if ((cat == P_68K && where68 == 0) || cat == P_PPC)
		(*boot_tl_hot[cat == P_PPC])[key & ~0xffu] += weight;
}

// Crash evidence (0.1.15), found by sampling: Mac OS code running in low
// memory (a jump through an empty pointer: a crash on a real Mac too), and
// each new value of Mac OS's last system error code (DSErrCode at 0x0AF0,
// the N of "an error of type N"). Used by the profiler thread only.
struct prof_nil_t { double first, last; uint32 pc, n; };
static prof_nil_t prof_nil[2];						// 68k, PowerPC
struct prof_err_t { double t; uint16 code; };
static prof_err_t prof_errs[16];
static int prof_nerrs;
static uint16 prof_dserr_last;

static void prof_crash_watch(double t, int cat, uint32 key, uint32 nat)
{
	// (0x2800-0x3000 is SheepShaver's own area, e.g. Execute68k's return
	// opcode at 0x284c: code runs there on purpose, 0.1.18)
	// 68k: only while Mac OS's 68k emulator itself runs (nat 0), where its
	// r24 is surely the 68k pc (in the nanokernel it can hold anything)
	// (68k pcs are even, PowerPC pcs multiples of 4: anything else is a
	// register caught mid-update, not code running)
	if (((cat == P_68K && !nat && !(key & 1)) || (cat == P_PPC && !(key & 3))) && key < 0x2800) {
		prof_nil_t &z = prof_nil[cat == P_PPC];
		if (!z.n++) {
			z.first = t;
			z.pc = key;
		}
		z.last = t;
	}
	const uint16 e = ReadMacInt16(0x0af0);			// DSErrCode
	if (e != prof_dserr_last) {
		prof_dserr_last = e;
		if (e && e < 0x8000 && prof_nerrs < 16) {	// 0xFFFF: low memory not set up yet
			prof_errs[prof_nerrs].t = t;
			prof_errs[prof_nerrs++].code = e;
		}
	}
}

static const char *prof_err_name(uint16 code)
{
	switch (code) {
	case 1: return "bus error";
	case 2: return "address error";
	case 3: return "illegal instruction";
	case 4: return "zero divide";
	case 9: return "unimplemented A-trap";
	case 10: return "unimplemented F-trap";
	case 11: return "hardware exception (PowerPC crash)";
	case 12: return "unimplemented trap";
	case 15: return "segment loader";
	case 25: return "out of memory";
	case 26: return "bad program launch";
	case 28: return "stack ran into heap";
	}
	return NULL;
}

// 0.1.48: one of ShapeShiftShaver's own routines, run by an EMUL_OP opcode
// from 68k code: the PowerPC pc is then that opcode's entry in the 68k
// emulator's table (ROM+0x380000, and the copy at ROM+0x480000 Mac OS uses).
// A fault there is ours, not the program's: Alex's Windows crash notice
// "at 40cff330" was GET_SCRAP (the clipboard), and nothing said so
static const char *const emul_op_names[] = {	// emul_op.h order
	"BREAK", "XPRAM1", "XPRAM2", "XPRAM3", "NVRAM1", "NVRAM2", "NVRAM3",
	"FIX_MEMTOP", "FIX_MEMSIZE", "FIX_BOOTSTACK",
	"SONY_OPEN (disk driver)", "SONY_PRIME (disk driver)", "SONY_CONTROL (disk driver)", "SONY_STATUS (disk driver)",
	"DISK_OPEN (disk)", "DISK_PRIME (disk)", "DISK_CONTROL (disk)", "DISK_STATUS (disk)",
	"CDROM_OPEN", "CDROM_PRIME", "CDROM_CONTROL", "CDROM_STATUS",
	"AUDIO_DISPATCH (sound)", "SOUNDIN_OPEN", "SOUNDIN_PRIME", "SOUNDIN_CONTROL", "SOUNDIN_STATUS", "SOUNDIN_CLOSE",
	"ADBOP (mouse, keyboard)", "INSTIME (timer)", "RMVTIME (timer)", "PRIMETIME (timer)", "MICROSECONDS",
	"ZERO_SCRAP (clipboard)", "PUT_SCRAP (clipboard to the computer)", "GET_SCRAP (clipboard from the computer)",
	"DEBUG_STR", "INSTALL_DRIVERS", "NAME_REGISTRY", "RESET (start-up)", "IRQ (interrupts)",
	"SCSI_DISPATCH", "SCSI_ATOMIC",
	"CHECK_SYSV", "NTRB_17_PATCH", "NTRB_17_PATCH2", "NTRB_17_PATCH3", "NTRB_17_PATCH4", "CHECKLOAD",
	"EXTFS_COMM (shared folder)", "EXTFS_HFS (shared folder)", "IDLE_TIME", "IDLE_TIME_2",
	"IDLE_TIME_END", "RESTART", "FMSCAN_RANGE (disk cache)", "FMSCAN_FILE (disk cache)", "FMSCAN_DIRTY (disk cache)",
	"FMSCAN_PLACE (disk cache)", "FMSCAN_FIND (disk cache)", "SYSTEM_CRASH",
};
static_assert(sizeof(emul_op_names) / sizeof(emul_op_names[0]) == OP_MAX, "emul_op_names: one per OP_ in emul_op.h");

static const char *sss_routine_at(uint32 pc)
{
	for (uint32 t = 0x380000; t <= 0x480000; t += 0x100000) {
		const uint32 entry = pc - (ROMBase + t);
		if (entry % 8 == 0 && entry / 8 >= M68K_EMUL_BREAK && entry / 8 < (uint32)M68K_EMUL_BREAK + OP_SYSTEM_CRASH)
			return emul_op_names[entry / 8 - M68K_EMUL_BREAK];
	}
	return NULL;
}

// 0.1.25: a place inside the 68k DR emulator (setting jit68k) has no name;
// 0.1.48: nor one of our own routines
static const char *prof_dr_place(uint32 pc)
{
	static char buf[96];
	if (const char *r = sss_routine_at(pc)) {
		snprintf(buf, sizeof(buf), " [ShapeShiftShaver's own routine %s]", r);
		return buf;
	}
	if (!DREmulatorReady)
		return "";
	if (pc - DR_EMULATOR_BASE < DR_EMULATOR_SIZE)
		return " [68k DR emulator's own code]";
	if (pc - DR_CACHE_BASE < DR_CACHE_SIZE)
		return " [68k code translated by the DR]";
	return "";
}

static void prof_crash_report(FILE *f)
{
	// a run in low memory counts when seen at least 3 times (2 ms apart)
	const bool nil68 = prof_nil[0].n >= 3, nilppc = prof_nil[1].n >= 3;
	const uint32 nexc = __atomic_load_n(&exc68_used, __ATOMIC_ACQUIRE);
	const bool any = prof_nerrs || nil68 || nilppc || ppc_illegal_count || ppc_trap_count || prof_stray_count
		|| prof_fault_count || prof_jump_count || nexc;
	fprintf(f, "Crash evidence (what a crashing program leaves behind):%s\n", any ? "" : " none seen");
	if (prof_nerrs) {
		fprintf(f, "  Mac OS error code (\"an error of type N\") became:");
		for (int i = 0; i < prof_nerrs; i++) {
			const char *nm = prof_err_name(prof_errs[i].code);
			fprintf(f, "%s %u%s%s%s at %.0f s", i ? "," : "", prof_errs[i].code,
					nm ? " (" : "", nm ? nm : "", nm ? ")" : "", prof_errs[i].t);
		}
		fprintf(f, "\n");
	}
	if (nexc) {									// 0.1.32: the 68k instructions themselves
		fprintf(f, "  68k instructions Mac OS's 68k emulator could not run (%u illegal: \"error of type 3\";\n"
				   "      %u F-line: \"type 10\"; a real Mac stops the program the same way), first places:\n",
				exc68_count[0], exc68_count[1]);
		for (uint32 i = 0; i < nexc; i++) {
			const exc68_t &e = exc68[i];
			char nm[48], rom[24] = "";
			prof_find_name68(e.pc, nm);
			if (e.pc - ROMBase < ROM_AREA_SIZE)
				snprintf(rom, sizeof(rom), " (ROM+%06x)", e.pc - ROMBase);
			fprintf(f, "    68k pc %08x%s%s%s%s%s: %s, %u time(s), %.0f-%.0f s, program \"%s\"\n", e.pc, rom,
					nm[0] ? " before " : "", nm, prof_dr_place(e.pc), "",
					e.vec == 0x2c ? "F-line" : "illegal", e.n, e.t0, e.t1, e.app);
			fprintf(f, "      words from there (for diagnosis only, not for publishing): %04x %04x %04x %04x %04x %04x %04x %04x\n",
					e.w[0] >> 16, e.w[0] & 0xffff, e.w[1] >> 16, e.w[1] & 0xffff,
					e.w[2] >> 16, e.w[2] & 0xffff, e.w[3] >> 16, e.w[3] & 0xffff);
			fprintf(f, "      interrupt mask %u\n", e.sr & 7);
			regs68_print(f, e.r);
		}
	}
	for (int k = 0; k < 2; k++)
		if (k ? nilppc : nil68)
			fprintf(f, "  %s code ran at a nil address (pc %08x first) in %u samples, %.0f-%.0f s:\n"
					   "    a jump through an empty pointer, a crash on a real Mac too\n",
					k ? "PowerPC" : "68k", prof_nil[k].pc, prof_nil[k].n, prof_nil[k].first, prof_nil[k].last);
	if (ppc_illegal_count || ppc_trap_count || prof_stray_count || prof_jump_count) {
		if (ppc_illegal_count || ppc_trap_count || prof_stray_count)
			fprintf(f, "  PowerPC instructions a G4 stops a program at, skipped (setting ignoreillegal):\n"
					   "      %u illegal, %u failed checks (tw/twi trap), %u ShapeShiftShaver instructions\n"
					   "      outside their places (data run as code); first places:\n",
					ppc_illegal_count, ppc_trap_count, prof_stray_count);
		if (callback_skip_count)
			fprintf(f, "      call-backs whose code was gone, returned to the system code that called them\n"
					   "      (setting callbackskip): %u; first caller %08x, last routine %08x\n",
					callback_skip_count, callback_skip_from, callback_skip_to);
		if (crash_stop_count)
			fprintf(f, "      programs stopped as a G4 stops them (SysError 3 called for them, setting\n"
					   "      crashstop): %u, the last at pc %08x\n", crash_stop_count, crash_stop_pc);
		if (prof_jump_count)
			fprintf(f, "  Mac OS jumped where there is no memory (ShapeShiftShaver stopped it, 0.1.24):\n");
		static const char *const kinds[] = {"illegal", "failed check (trap)", "ShapeShiftShaver instruction",
											"memory fault", "jump where there is no memory"};
		for (int i = 0; i < 6 && prof_ills[i].n; i++) {
			const prof_ill_t &e = prof_ills[i];
			char nm[48], nl[48], no[48];
			prof_find_name(e.pc, nm);
			prof_find_name(e.lr, nl);
			if (e.kind == ILL_JUMP) {				// op: the last new block before the jump
				prof_find_name(e.op, no);
				fprintf(f, "    pc %08x: %s, %.0f s; last new block %08x%s%s%s; lr %08x%s%s%s\n",
						e.pc, kinds[e.kind], e.t0, e.op, no[0] ? " (" : "", no, no[0] ? ")" : "",
						e.lr, nl[0] ? " (" : "", nl, nl[0] ? ")" : "");
				continue;
			}
			fprintf(f, "    pc %08x%s%s%s%s: %s, opcode %08x, %u times, %.0f-%.0f s; called from %08x%s%s%s; program \"%s\"\n",
					e.pc, nm[0] ? " (" : "", nm, nm[0] ? ")" : "", prof_dr_place(e.pc), kinds[e.kind], e.op, e.n, e.t0, e.t1,
					e.lr, nl[0] ? " (" : "", nl, nl[0] ? ")" : "", e.app);
		}
	}
	if (prof_fault_count) {
		fprintf(f, "  memory faults skipped (setting ignoresegv): %u (each access was skipped: a read\n"
				   "      then gives a wrong value, a write is lost):\n", prof_fault_count);
		for (int i = 0; i < 4 && prof_faults[i].n; i++) {
			const prof_fault_t &e = prof_faults[i];
			char nm[48];
			prof_find_name(e.pc, nm);
			fprintf(f, "    pc %08x%s%s%s%s: %u times, %.0f-%.0f s, first address %08x, last %08x, program \"%s\"\n", e.pc,
					nm[0] ? " (" : "", nm, nm[0] ? ")" : "", prof_dr_place(e.pc), e.n, e.t0, e.t1, e.first, e.addr, e.app);
			char hp[200];
			fprintf(f, "      made by %s\n", prof_host_place(e.host, hp, sizeof(hp)));
			if (RAMBase && e.addr < RAMSize)		// RAM there on a real Mac (RAM from 0)
				fprintf(f, "      (RAM on a real Mac, where RAM starts at 0; here it starts at %08x)\n", RAMBase);
			if (!in_68k_emulator(e.pc)) {
				fprintf(f, "      registers at the first one, lr %08x:", e.lr);
				for (int j = 0; j < 32; j++)
					fprintf(f, "%s%08x", j % 8 ? " " : "\n        ", e.g[j]);
				fprintf(f, "\n      code from there (for diagnosis only, not for publishing):");
				for (int j = 0; j < 16; j++)
					fprintf(f, "%s%08x", j % 8 ? " " : "\n        ", e.code[j]);
				fprintf(f, "\n");
			}
		}
		if (prof_first68.pc) {
			fprintf(f, "  68k code at its first wild access (pc %08x):\n", prof_first68.pc);
			regs68_print(f, prof_first68);
		}
		if (prof_dr_regs[8]) {
			const uint32 r7 = prof_dr_regs[6];
			fprintf(f, "  68k DR emulator at its first fault: pc %08x lr %08x r3 %08x r4 %08x r5 %08x r6 %08x r7 %08x r31 %08x\n",
					prof_dr_regs[0], prof_dr_regs[1], prof_dr_regs[2], prof_dr_regs[3], prof_dr_regs[4],
					prof_dr_regs[5], r7, prof_dr_regs[7]);
			if (r7 - DR_CACHE_BASE < DR_CACHE_SIZE - 16)	// its table entry there now
				fprintf(f, "      words at r7 now: %08x %08x %08x %08x\n", ReadMacInt32(r7),
						ReadMacInt32(r7 + 4), ReadMacInt32(r7 + 8), ReadMacInt32(r7 + 12));
		}
	}
}

// r69: a program that runs into data is stopped the way a real Mac stops it.
// Before (M4 and Mac Pro, 19-20 Dec, both at Shut Down): the illegal
// instructions were skipped one by one and the program went on through its
// data, millions of them; Mac OS then died inside an interrupt (M4) or the
// Shut Down never ended (Mac Pro). A G4 raises an exception at the first one
// and Mac OS quits that program ("unexpectedly quit... error of type 3").
// Here the program is made to call SysError(3) itself, through
// InterfaceLib's own entry: Mac OS does all the rest, nothing of ours stays
// on its stack. Only for native code of the main loop (not inside an
// interrupt or one of our calls, not the 68k emulators); anything else is
// skipped as before. Called by the CPU loop at the end of the block where
// two illegal instructions came in a row. Setting crashstop.
static void crash_stop_hook(void)
{
	if (ppc_cpu)
		ppc_cpu->crash_stop();
}

// Emulator thread (execute_illegal's hook, execute_sheep): count the place
static void prof_note_illegal(uint32 pc, uint32 op, int kind)
{
	for (int i = 0; i < 6; i++) {
		prof_ill_t &e = prof_ills[i];
		if (e.n && (e.pc != pc || e.kind != kind))
			continue;
		if (!e.n) {
			e.pc = pc;
			e.kind = kind;
			e.t0 = prof_t_now;
			cur_app_name(e.app);
		}
		e.n++;
		e.op = op;
		e.lr = ppc_cpu ? ppc_cpu->prof_lr() : 0;
		e.t1 = prof_t_now;
		break;
	}
	if (!crash_notice) {
		crash_notice_kind = kind;
		crash_notice_pc = pc;
		crash_notice_addr = op;
		crash_notice = 1;
	}
}

static void prof_illegal_hook(uint32 pc, uint32 op, int kind)
{
	prof_note_illegal(pc, op, kind);
}

// 0.1.24: Mac OS jumped where no memory is (ppc-cpu.cpp asks before a new
// block's first fetch). Catalina, 7 Dec, DR on: the fetch at 68081334 faulted
// and the fault handler crashed. A real Mac stops there with a system error:
// say where, keep the evidence in the profile, quit as after a crash (disks
// closed and flushed, profile written). Emulator thread: alerts are allowed.
// r81: once the desktop is there, a native program that does it is stopped
// alone, as for illegal instructions (crash_stop). True: do not fetch.
static bool stray_jump_hook(uint32 pc)
{
	if (mac_readable(pc))						// memory after all (not in the list)
		return false;
	sheepshaver_cpu * const cpu = ppc_cpu;
	const uint32 from = ppc_last_block_pc, lr = cpu->prof_lr(), ctr = cpu->prof_ctr();
	const bool in68k = ReadMacInt32(XLM_RUN_MODE) == MODE_68K;
	const uint32 pc68 = cpu->prof_gpr(24);
	prof_jump_count++;
	prof_note_illegal(pc, from, ILL_JUMP);		// op field: the block it came from
	if (video_startup_over() && cpu->ask_crash_stop())
		return true;
	const bool dr = DREmulatorReady && (in68k || !video_startup_over())	// (r81: see crash_notice_show)
		&& ReadMacInt32(KernelDataAddr + 0x1a00) - DR_EMULATOR_BASE < DR_EMULATOR_SIZE;
	char nf[48], where68[40] = "", msg[900];
	prof_find_name(from, nf);
	if (in68k)
		snprintf(where68, sizeof(where68), "; 68k pc %08x", pc68);
	snprintf(msg, sizeof(msg), "Mac OS jumped to address %08x, where there is no memory "
			 "(last new block: %08x%s%s%s; lr %08x, ctr %08x%s).\n\n"
			 "A real Mac stops there with a system error. ShapeShiftShaver quits now: disks "
			 "closed, profile written (please send it).%s",
			 pc, from, nf[0] ? " " : "", nf, "", lr, ctr, where68,
			 dr ? "\n\nThe 68k DR emulator was on: it is now OFF for the next start "
				  "(the settings can turn it on again)." : "");
	if (dr) {
		PrefsReplaceBool("jit68k", false);
		SavePrefs();
	}
	char why[200];
	snprintf(why, sizeof(why), "Mac OS jumped to %08x, where there is no memory (from %08x, lr %08x, ctr %08x)%s",
			 pc, from, lr, ctr, dr ? "; 68k DR emulator on (now off)" : "");
	SetQuitReason(why);
	fprintf(stderr, "%s\n", msg);
	if (!getenv("SSS_NO_ALERTS"))				// headless test runs
		ErrorAlert(msg);
	QuitEmulator();
	return true;
}

// Once per session, at an interrupt (emulator thread, between instructions):
// a real Mac stops a program at these, with "unexpectedly quit"; here it
// goes on, so say it while there is time to save (0.1.22)
static void crash_notice_show(void)
{
	// r72: only a call-back whose code was gone, returned to its caller: no
	// program crashed, nothing to save in a hurry (the profile says it), and
	// the next real crash still gets its message
	if (callback_skip_count && !crash_stop_count && crash_notice_pc - callback_skip_to <= 8) {
		crash_notice = 0;
		return;
	}
	crash_notice = 2;
	char nm[48], what[160], msg[1100];
	prof_find_name(crash_notice_pc, nm);
	switch (crash_notice_kind) {
	case ILL_TRAP:
		snprintf(what, sizeof(what), "a check failed (trap instruction %08x)", crash_notice_addr);
		break;
	case ILL_STRAY:
		snprintf(what, sizeof(what), "it ran data as code (%08x)", crash_notice_addr);
		break;
	case ILL_FAULT:
		snprintf(what, sizeof(what), "it used an address where nothing is (%08x)", crash_notice_addr);
		break;
	case ILL_JUMP:
		snprintf(what, sizeof(what), "it jumped where nothing is");
		break;
	default:
		snprintf(what, sizeof(what), "it ran an illegal instruction (%08x)", crash_notice_addr);
		break;
	}
	// 0.1.25: in the 68k DR emulator's own code: off from the next start
	const bool dr = crash_notice_kind == ILL_FAULT && DREmulatorReady
		&& crash_notice_pc - DR_EMULATOR_BASE < DR_EMULATOR_SIZE;
	// 0.1.67: on Intel processors (Mac, Linux, Windows) a crash with it on may
	// be its doing wherever it shows (Mac Pro, 16 Dec: 3 s into the start-up,
	// first seen in the other 68k emulator's code, so the message did not name
	// the DR and it stayed on; the cause: r77, execute_68k): there, off from
	// the next start for any crash, and said
#if defined(__aarch64__) || defined(__arm64__)
	const bool dr_too = false;
#else
	// r81: only before the desktop is there, where the next start could fail
	// too. After it a program's own crash is the likely one (Acrobat Reader,
	// 26 Dec: DR switched off for nothing)
	const bool dr_too = !dr && DREmulatorReady && !video_startup_over();
#endif
	if ((dr || dr_too) && PrefsFindBool("jit68k")) {
		PrefsReplaceBool("jit68k", false);
		SavePrefs();
	}
	const char *ours = sss_routine_at(crash_notice_pc);	// 0.1.48
	if (dr)
		snprintf(msg, sizeof(msg), "The 68k DR emulator (Mac OS's translating 68k emulator) "
				 "has crashed: %s at %08x.\n\n"
				 "Mac OS goes on, but it may misbehave from now on, and what it saves may be damaged.\n\n"
				 "Save your work, then shut down Mac OS. The DR emulator is now OFF for the next start "
				 "(the settings can turn it on again). The profile has the details.",
				 what, crash_notice_pc);
	else if (ours)
		snprintf(msg, sizeof(msg), "ShapeShiftShaver itself went wrong, in its own routine %s called by "
				 "Mac OS: %s at %08x.\n\n"
				 "This is a ShapeShiftShaver bug, not the program's: please send the profile.\n\n"
				 "Mac OS goes on, but it may misbehave from now on, and what it saves may be damaged. "
				 "Save your work, then restart Mac OS (Special menu).",
				 ours, what, crash_notice_pc);
	else
		snprintf(msg, sizeof(msg), crash_stop_count
			 ? "A program in Mac OS has crashed: %s at %08x%s%s%s.\n\n"
			 "It has been stopped as a real Mac stops it: Mac OS says which program "
			 "\"has unexpectedly quit\". The other programs go on, but the crashed one may have "
			 "damaged what they hold in memory.\n\n"
			 "Save your work, then restart Mac OS (Special menu). This message comes once per "
			 "session; the profile lists every place."
			 : "A program in Mac OS has crashed: %s at %08x%s%s%s.\n\n"
			 "A real Mac would stop it there (\"unexpectedly quit\"). ShapeShiftShaver skips "
			 "the instruction and lets it go on (settings ignoreillegal, ignoresegv), but it may "
			 "misbehave from now on, and what it saves may be damaged. If it goes round in circles, "
			 "it is stopped as on a real Mac.\n\n"
			 "Save your work, then restart Mac OS (Special menu). This message comes once per "
			 "session; the profile lists every place.",
			 what, crash_notice_pc, nm[0] ? " (" : "", nm, nm[0] ? ")" : "");
	if (dr_too && strlen(msg) < sizeof(msg) - 260)
		strcat(msg, "\n\nThe 68k DR emulator was on and may be the cause: it is now OFF for the next start "
					"(the settings can turn it on again).");
#if SSS_COMMON_ENGINE
	if (engine_on && strlen(msg) < sizeof(msg) - 260) {	// r81: on trial: its part must be known
		if (!video_startup_over()) {
			PrefsReplaceBool("commonengine", false);
			SavePrefs();
			strcat(msg, "\n\nThe translator shared with Ptolemy (on trial) was on: it is now OFF for the next start.");
		} else
			strcat(msg, "\n\nThe translator shared with Ptolemy (on trial) was on: if it happens again, try the same without it.");
	}
#endif
	fprintf(stderr, "%s\n", msg);
	if (!getenv("SSS_NO_ALERTS"))			// headless test runs
		WarningAlert(msg);
}

// Network events (0.1.22): connections made, failed or lost, Open
// Transport loading or unloading its network stack, network stuck
static void prof_net_event_line(void *ctx, uint64 us, const char *text)
{
	FILE *f = (FILE *)ctx;
	if (!text)
		fprintf(f, "    ...\n");
	else
		fprintf(f, "  %7.1f s  %s\n", us > prof_t0_us ? (us - prof_t0_us) / 1e6 : 0.0, text);
}

// Disks and CDs (0.1.51): drives opened, discs in, ejects, drops
static void prof_media_events(FILE *f)
{
	fprintf(f, "Disk and CD-ROM events (first 16 and last 16):\n");
	const uint32 n = media_events_get(prof_net_event_line, f);
	if (!n)
		fprintf(f, "    none\n");
	else if (n > 32)
		fprintf(f, "    (%u events in all)\n", n);
}

static void prof_net_events(FILE *f)
{
	fprintf(f, "Network events (first 16 and last 48):\n");
	const uint32 n = ether_events_get(prof_net_event_line, f);
	if (!n)
		fprintf(f, "    none\n");
	else if (n > 64)
		fprintf(f, "    (%u events in all)\n", n);
	if (num_rx_dropped || num_rx_no_mem || num_rx_no_unitdata_mem)
		fprintf(f, "  arriving packets dropped by the Mac side: %d no stream took them, %d no buffer\n",
				num_rx_dropped, num_rx_no_mem + num_rx_no_unitdata_mem);
	HwCompte w;							// (numbers only: no address, no header, ever)
	hw_compte(&w);
	if (w.demandes)
		fprintf(f, "  the web by this computer for Mac programs ('SSSh', %s): %u request(s), %u failed, %u open now, %.1f MB received\n",
				hw_sys_nom(), (unsigned)w.demandes, (unsigned)w.echecs, (unsigned)w.ouvertes, w.octets / 1048576.0);
}

// Sampler thread: a network that stopped moving (0.1.22). Packets wait for
// Mac OS to take them, or Mac OS's packets wait for the slirp thread, for
// 3 s: say so once per stretch (the event list shows when)
static void prof_net_watch(void)
{
	static bool ack_said, slirp_said;
	static uint32 got_seen;
	static uint64 got_since;
	const uint64 now = GetTicks_usec(), since = ether_ack_wait_since;
	if (since && now > since && now - since > 3000000) {
		if (!ack_said) {
			ack_said = true;
			ether_event("arrived packets wait: Mac OS has not taken them for 3 s");
		}
	} else if (!since)
		ack_said = false;
	const uint32 put = ether_m2s_put, got = ether_m2s_got;
	if (put == got || got != got_seen) {
		got_seen = got;
		got_since = now;
		if (put == got)
			slirp_said = false;
	} else if (now - got_since > 3000000 && !slirp_said) {
		slirp_said = true;
		const uint64 turn = ether_sl_turn_us;
		ether_event("Mac OS's packets wait: slirp has not taken them for 3 s (%u waiting, slirp's last turn %.1f s ago)",
					put - got, turn && now > turn ? (now - turn) / 1e6 : -1.0);
	}
}

void prof_loop(void)
{
	const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	prof_t0_us = GetTicks_usec();
	uint32 win_idle = 0, win_all = 0;
#if PPC_ENABLE_JIT
	uint32 inval_seen = ppc_jit_inval_n;
#endif
	double win_start = 0;
	bool prev_idle = false;
	while (!prof_quit) {
		// Every 2 ms, every 20 ms while Mac OS sleeps (fewer host wakeups when
		// idle: profiling every session costs ~1 % of a core while busy); a
		// sample then counts for the 10 periods it stands for
		const int weight = prev_idle ? 10 : 1;
		std::this_thread::sleep_for(std::chrono::milliseconds(2 * weight));
		const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		prof_net_watch();
		sheepshaver_cpu *c = ppc_cpu;
		if (!c)
			continue;
		int cat, where68 = 0;
		uint32 key = 0, nat = 0;
		double fpu = 0, vec = 0, insns = 0;
		const int w = prof_where;
#if PPC_ENABLE_JIT
		if (w == PROF_GUEST && ppc_jit_busy)
			cat = P_JIT;						// the JIT compiling or discarding code
		else
#endif
		if (w == PROF_IDLE)
			cat = P_IDLE;
		else if (w == PROF_HOST) {
			cat = P_HOST;
			key = prof_host_op;
		} else if (ReadMacInt32(XLM_RUN_MODE) == MODE_68K) {
			cat = P_68K;
			key = c->prof_gpr(24);					// 68k pc (68k emulator register)
			const uint32 pc = c->prof_pc();
			// Mac OS's 68k emulator runs from its copy at ROM+400000 (ROM+360000
			// in the ROM file); the DR emulator (setting jit68k) from its own
			// copy and its translation cache; anything else in 68k mode
			// (nanokernel, code called without a mode switch) is named in the report
			const uint32 off = pc - ROMBase;
			if (off >= 0x360000 && off < 0x500000) {
				where68 = 0;
				// r75: SynchIdleTime's head (our copy at ROM+2fd280, rom_patches.cpp
				// IDLE_PATCH_SPACE: jsr, IDLE_TIME_2, _A0DD, IDLE_TIME_END) is Mac
				// OS waiting (the wait in _A0DD), not 68k work: idle
				if (key - (ROMBase + 0x2fd280) < 0x10)
					cat = P_IDLE;
			} else {
				nat = pc | 1;						// (crash watch: not a 68k pc sample)
				where68 = (pc - DR_CACHE_BASE) < DR_CACHE_SIZE ? 1 : (pc - DR_EMULATOR_BASE) < DR_EMULATOR_SIZE ? 2 : 3;
			}
		} else {
			cat = P_PPC;
			key = c->prof_pc();
			// Instruction mix: this one (interpreter), or the rest of its
			// block (JIT: pc points to block starts), each weighing 1/len
			uint32 a = key;
			int len = 0, f = 0, v = 0;
			do {
				if (!prof_mapped(a))
					break;
				const int k = prof_kind(ReadMacInt32(a));
				f += (k & 3) == 1;
				v += (k & 3) == 2;
				len++;
				a += 4;
				if (k & 4)
					break;
			} while (prof_jit && len < 32);
			if (len) {
				fpu = (double)f / len;
				vec = (double)v / len;
				insns = 1;
			}
		}
		// Settings window (0.1.25) or one of our message boxes (0.1.47): Mac OS waits
		const bool paused = prof_settings_open || prof_box_open;
		if (paused) {
			cat = P_IDLE;
			key = nat = 0;
			where68 = 0;
			fpu = vec = insns = 0;
			if (prof_settings_open)
				prof_paused_s += 0.002 * weight;
			else
				prof_box_paused_s += 0.002 * weight;
		}
		prev_idle = cat == P_IDLE;
		prof_crash_watch(t, cat, key, nat);
		for (int r = 0; r < weight; r++) {
			prof_add(prof_all, cat, key, fpu, vec, insns, where68, nat);
			if (prof_boot_end >= 0)
				prof_add(prof_work, cat, key, fpu, vec, insns, where68, nat);
		}

		const size_t s = (size_t)(t / 10);
		if (prof_slices->size() <= s && !prof_slices->empty())
			prof_slice_close(prof_slices->size() - 1);
		while (prof_slices->size() <= s) {
			uint32 c[PC_N];
			prof_counts(c);
			prof_slices->push_back(std::vector<uint32>(P_N + PC_N, 0));
			for (int i = 0; i < PC_N; i++)		// counters at the slice start
				prof_slices->back()[P_N + i] = c[i];
		}
		(*prof_slices)[s][cat] += weight;
		if ((cat == P_68K && where68 == 0) || cat == P_PPC)
			(*prof_slice_hot[cat == P_PPC])[key & ~0xffu] += weight;
		boot_tl_sample(t, cat, key, where68, weight);

		// Hang watch (see prof_hang_t)
		{
			static uint32 calls_seen;
			static double calls_t, calls_cpu_t = -10;
			static uint32 calls_cpu_ms;		// emulator CPU time near calls_t (0.1.27: a
			static bool in_stretch;			// stretch is seen 20 s after it started)
			prof_hang_t &h = prof_hang_cur;
			if (idle_calls != calls_seen || cat == P_IDLE) {
				calls_seen = idle_calls;
				calls_t = t;
				if (t - calls_cpu_t >= 1.0) {	// once a second is enough (a system call)
					calls_cpu_ms = prof_cpu_emu_ms();
					calls_cpu_t = t;
				}
				if (in_stretch && h.end - h.start > prof_hang.end - prof_hang.start)
					prof_hang = h;				// keep the longest
				in_stretch = false;
			} else if (t - calls_t >= 20 && (prof_boot_end >= 0 || idle_calls) && (cat == P_PPC || cat == P_68K)) {
				if (!in_stretch) {
					in_stretch = true;
					prof_hang_count++;
					h.start = calls_t;
					h.cpu_start_ms = calls_cpu_ms;	// at the start, not now: 0.1.24-0.1.26 said
					h.cpu_end_ms = prof_cpu_emu_ms();	// "PAUSED" when the session ended right away
					prof_hang_snapshot(h, c, t);
					prof_write_due = true;		// keep it even if the app is force-quit
				} else if (t - h.snap_t >= 10.0 * (h.ntrail + 1) && h.ntrail < 12) {
					const bool m68k = cat == P_68K;
					h.trail_pc[h.ntrail] = m68k ? c->prof_gpr(24) : c->prof_pc();
					h.trail_lr[h.ntrail++] = m68k ? 0 : c->prof_lr();
				}
				h.end = t;
				h.cpu_end_ms = prof_cpu_emu_ms();
			}
		}

		// Freeze watch (see prof_freeze_t)
		{
			static uint32 served_seen, served_cpu_ms;
			static double served_t, served_cpu_t = -10, last_t;
			const uint32 served = TickStats[3];
			if (served != served_seen || paused || t - last_t > 2) {	// (> 2 s between samples: asleep)
				served_seen = served;
				served_t = t;
				if (t - served_cpu_t >= 1.0) {		// once a second is enough (a system call)
					served_cpu_ms = prof_cpu_emu_ms();
					served_cpu_t = t;
				}
				prof_freeze_on = false;
			} else if (served && !prof_freeze_on && t - served_t >= 10) {
				prof_freeze_on = true;
				if (!prof_freeze_count++) {
					const double span = t - served_cpu_t;
					prof_freeze_snap(c, served_t, t,
									 span > 0 ? (prof_cpu_emu_ms() - served_cpu_ms) / (10.0 * span) : 0);
				}
				prof_write_due = true;				// keep it even if the app is force-quit
			}
			last_t = t;
		}

		// Once a second: bytes moved by the disk driver and the host folder
		{
			static int io_sec = -1;
			static uint64 io_last[4];
			const int sec = (int)t;
			if (sec != io_sec) {
				const uint64 v[4] = { disk_bytes_read, disk_bytes_written, extfs_bytes_read, extfs_bytes_written };
				for (int i = 0; i < 4; i++) {
					if (io_sec >= 0 && v[i] - io_last[i] > prof_io_max[i])
						prof_io_max[i] = v[i] - io_last[i];
					io_last[i] = v[i];
				}
				io_sec = sec;
			}
		}

#if PPC_ENABLE_JIT
		// Invalidations since the last sample (the CPU thread fills a ring;
		// if more than its size came in 2 ms, the oldest are not counted)
		const uint32 n_inval = ppc_jit_inval_n;
		if (n_inval - inval_seen > PPC_JIT_INVAL_LOG) {
			prof_inval_unplaced += n_inval - inval_seen - PPC_JIT_INVAL_LOG;	// r75: said in the report
			inval_seen = n_inval - PPC_JIT_INVAL_LOG;
		}
		for (; inval_seen != n_inval; inval_seen++) {
			const uint32 e = ppc_jit_inval_log[inval_seen & (PPC_JIT_INVAL_LOG - 1)];
			const uint32 k = (e & ~(uint32)4095) | (e & 1);
			prof_all->inval[k]++;
			if (prof_boot_end >= 0)
				prof_work->inval[k]++;
		}
#endif

		// Boot ends with the first 5 s window mostly idle, after 10 s (time
		// paused by the Settings window does not count)
		if (!paused) {
			win_all += weight;
			win_idle += cat == P_IDLE ? weight : 0;
		}
		if (t - win_start >= 5) {
			if (prof_boot_end < 0 && t >= 10 && win_all && win_idle * 10 >= win_all * 7) {
				prof_boot_end = win_start;
				prof_counts(prof_counts0);
				prof_tm_boot_mark();		// Time Manager figures: from here on (0.1.58)
			}
			win_start = t;
			win_all = win_idle = 0;
		}
		prof_secs = t;
		prof_t_now = t;
		// 0.1.17: the profile is also written every 2 minutes and when a stuck
		// stretch is noticed, same file each time: after a force-quit (frozen
		// emulator) the last one is still there
		if (prof_write_due || t - prof_last_write >= 120) {
			prof_write_due = false;
			prof_last_write = t;
			prof_write();
		}
		if (prof_test_secs > 0 && t >= prof_test_secs) {	// test runs: report, then quit
			prof_write();
			fflush(stdout);
			_exit(0);
		}
	}
}

// Trap whose ROM routine starts at or before a ROM offset (the ROM's trap
// table, ROM+0x22): names the Mac OS routine a hot ROM spot belongs to
// (A03B = Delay, A0AD = Gestalt...). 0 if none within 1 KB.
static uint16 prof_rom_trap(uint32 off, uint32 &delta)
{
	static std::vector<std::pair<uint32, uint16> > h;
	if (h.empty()) {
		const uint32 lp = ReadMacInt32(ROMBase + 0x22);
		if (lp < ROM_SIZE - 0x1400)
			for (int i = 0; i < 0x500; i++) {
				const uint32 o = ReadMacInt32(ROMBase + lp + 4 * i);
				if (o && o < ROM_SIZE)
					h.push_back(std::make_pair(o, (uint16)(i < 0x400 ? 0xa800 + i : 0xa000 + i - 0x400)));
			}
		std::sort(h.begin(), h.end());
		if (h.empty())
			h.push_back(std::make_pair(0xffffffffu, (uint16)0));
	}
	auto it = std::upper_bound(h.begin(), h.end(), std::make_pair(off, (uint16)0xffff));
	if (it == h.begin())
		return 0;
	--it;
	delta = off - it->first;
	return delta < 0x400 ? it->second : 0;
}

void prof_hot(FILE *f, const char *title, const std::unordered_map<uint32, uint32> &m, uint64 total, int kind,
			  const std::unordered_map<uint32, uint32> *fine = NULL)
{
	std::vector<std::pair<uint32, uint32> > v(m.begin(), m.end());
	std::sort(v.begin(), v.end(), [](const std::pair<uint32, uint32> &x, const std::pair<uint32, uint32> &y) { return x.second > y.second; });
	fprintf(f, "  %s\n", title);
	int ram_dumps = 0;			// 0.1.26: the first 3 RAM loops, whatever their rank
	for (size_t i = 0; i < v.size() && i < 12; i++) {
		const double pct = 100.0 * v[i].second / (double)total;
		if (pct < 0.5)
			break;
		char where[48];
		if (kind == 2)
			snprintf(where, sizeof(where), v[i].first >= PROF_NATIVE_OP ? "NATIVE_OP %u" : "EMUL_OP %u",
					 v[i].first >= PROF_NATIVE_OP ? v[i].first - PROF_NATIVE_OP : v[i].first);
		else if ((v[i].first - ROMBase) < ROM_AREA_SIZE)
			snprintf(where, sizeof(where), "%08x (ROM+%06x)", v[i].first, v[i].first - ROMBase);
		else
			snprintf(where, sizeof(where), "%08x", v[i].first);
		// 0.1.19: name of the routine found after that code (68k: MacsBug
		// name, PowerPC: traceback table), when the code carries one: tells
		// which Mac OS or program routine the time goes to
		char nm[48] = "";
		if (kind == 0)
			prof_find_name68(v[i].first, nm);
		else if (kind == 1)
			prof_find_name(v[i].first, nm);
		else if (v[i].first < OP_MAX)			// 0.1.55: our routines by name
			snprintf(nm, sizeof(nm), "%s", emul_op_names[v[i].first]);
		fprintf(f, "    %-22s %5.1f %%%s%s\n", where, pct, nm[0] ? "   " : "", nm);
		// 0.1.21, 68k: the hottest 16 bytes of the block (a 2-instruction
		// wait loop, a string loop...) and the ROM trap it follows
		if (fine) {
			uint32 best = 0, hits = 0;
			for (const auto &e : *fine)
				if ((e.first & ~0xffu) == v[i].first && e.second > hits) {
					best = e.first;
					hits = e.second;
				}
			if (hits) {
				char tr[40] = "";
				uint32 d = 0;
				uint16 trap = (best - ROMBase) < ROM_SIZE ? prof_rom_trap(best - ROMBase, d) : 0;
				if (trap)
					snprintf(tr, sizeof(tr), ", after trap %04X +%03x", trap, d);
				fprintf(f, "        hottest 16 bytes: %08x (%.0f %% of the block%s)\n", best, 100.0 * hits / v[i].second, tr);
				// 0.1.24: the code of the 3 hottest loops in RAM (System file
				// patches, programs: not in the ROM file), to name the routine.
				// The bytes are Apple's or the program's: never publish them.
				// (0.1.26: the first 3 in RAM, not only RAM ones among the top 3)
				if (kind == 0 && ram_dumps < 3 && (best - RAMBase) < RAMSize && prof_mac_ok(best - 32, 64)) {
					ram_dumps++;
					fprintf(f, "        code from %08x (for diagnosis only, not for publishing):\n", best - 32);
					for (int r = 0; r < 4; r++) {
						fprintf(f, "         ");
						for (int w = 0; w < 4; w++)
							fprintf(f, " %08x", ReadMacInt32(best - 32 + 16 * r + 4 * w));
						fprintf(f, "\n");
					}
				}
			}
		}
	}
}

/*
 *  QuickDraw's share of the time (0.1.65, ORCHESTRE 002 point 7a: how much
 *  of the work a host QuickDraw could take). Its routines are found in Mac
 *  OS's trap tables (OS traps at 0x400, toolbox traps A800-ABFF at 0xE00):
 *  an entry is 68k code, or a routine descriptor (0xAAFE, Inside Macintosh:
 *  PowerPC System Software 2-21) whose PowerPC records point to transition
 *  vectors. Each sampled 256-byte block counts for the nearest entry at or
 *  below it (within 64 KB): an estimate, the inner code of a routine lying
 *  after its entry (as prof_rom_trap does for 68k ROM code).
 */

static bool prof_is_qd_trap(uint16 t)
{
	if (t >= 0xa850 && t <= 0xa856) return t != 0xa854;	// cursor (A854: UprString)
	if (t >= 0xa862 && t <= 0xa865) return true;		// colors, GetPixel
	if (t >= 0xa86d && t <= 0xa887) return true;		// ports, points, text
	if (t >= 0xa888 && t <= 0xa88e) return true;		// text (A88F: OSDispatch)
	if (t >= 0xa890 && t <= 0xa8fc) return t != 0xa895 && t != 0xa89f && t != 0xa8b5;	// ShutDown, -, ScriptUtil
	if (t >= 0xaa00 && t <= 0xaa40) return true;		// Color QuickDraw, GDevices, Color Manager
	if (t >= 0xaa49 && t <= 0xaa51) return t != 0xaa4b;	// (AA41-AA48 windows, controls; AA4B NewCDialog)
	return t == 0xa817 || t == 0xab1d;					// CopyMask, QDExtensions (GWorlds)
}

static const char *prof_qd_name(uint16 t)
{
	static const struct { uint16 t; const char *n; } names[] = {
		{0xa817, "CopyMask"}, {0xa851, "SetCursor"}, {0xa852, "HideCursor"}, {0xa853, "ShowCursor"},
		{0xa862, "ForeColor"}, {0xa863, "BackColor"}, {0xa865, "GetPixel"},
		{0xa86e, "InitGraf"}, {0xa870, "LocalToGlobal"}, {0xa871, "GlobalToLocal"}, {0xa873, "SetPort"},
		{0xa874, "GetPort"}, {0xa878, "SetOrigin"}, {0xa879, "SetClip"}, {0xa87a, "GetClip"},
		{0xa87b, "ClipRect"}, {0xa882, "StdText"}, {0xa883, "DrawChar"}, {0xa884, "DrawString"},
		{0xa885, "DrawText"}, {0xa886, "TextWidth"}, {0xa88b, "GetFontInfo"}, {0xa88c, "StringWidth"},
		{0xa88d, "CharWidth"}, {0xa890, "StdLine"}, {0xa891, "LineTo"}, {0xa892, "Line"}, {0xa893, "MoveTo"},
		{0xa8a0, "StdRect"}, {0xa8a1, "FrameRect"}, {0xa8a2, "PaintRect"}, {0xa8a3, "EraseRect"},
		{0xa8a4, "InvertRect"}, {0xa8a5, "FillRect"}, {0xa8aa, "SectRect"}, {0xa8ab, "UnionRect"},
		{0xa8af, "StdRRect"}, {0xa8b6, "StdOval"}, {0xa8bd, "StdArc"}, {0xa8c5, "StdPoly"},
		{0xa8d1, "StdRgn"}, {0xa8d8, "NewRgn"}, {0xa8d9, "DisposeRgn"}, {0xa8dc, "CopyRgn"},
		{0xa8df, "RectRgn"}, {0xa8e0, "OffsetRgn"}, {0xa8e4, "SectRgn"}, {0xa8e5, "UnionRgn"},
		{0xa8e6, "DiffRgn"}, {0xa8e7, "XorRgn"}, {0xa8e8, "PtInRgn"}, {0xa8e9, "RectInRgn"},
		{0xa8eb, "StdBits"}, {0xa8ec, "CopyBits"}, {0xa8ed, "StdTxMeas"}, {0xa8ef, "ScrollRect"},
		{0xa8f6, "DrawPicture"}, {0xaa03, "NewPixMap"}, {0xaa04, "DisposePixMap"}, {0xaa06, "SetPortPix"},
		{0xaa07, "NewPixPat"}, {0xaa08, "DisposePixPat"}, {0xaa0e, "FillCRect"}, {0xaa14, "RGBForeColor"}, {0xaa15, "RGBBackColor"},
		{0xaa16, "SetCPixel"}, {0xaa17, "GetCPixel"}, {0xaa18, "GetCTable"}, {0xaa1f, "PlotCIcon"}, {0xaa31, "SetGDevice"},
		{0xaa32, "GetGDevice"}, {0xaa33, "Color2Index"}, {0xaa34, "Index2Color"}, {0xaa35, "InvertColor"}, {0xaa36, "RealColor"}, {0xaa50, "SeedCFill"},
		{0xaa51, "CopyDeepMask"}, {0xab1d, "QDExtensions (GWorlds)"},
	};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (names[i].t == t)
			return names[i].n;
	return "";
}

// Entries (address, trap), sorted; an address shared with a non-QuickDraw
// trap (a common dispatcher, "unimplemented") keeps that trap
static void prof_trap_entries(std::vector<std::pair<uint32, uint16> > &ppc, std::vector<std::pair<uint32, uint16> > &m68)
{
	for (int i = 0; i < 256 + 1024; i++) {
		const uint16 trap = i < 256 ? 0xa000 + i : 0xa800 + (i - 256);
		const uint32 e = ReadMacInt32(i < 256 ? 0x400 + 4 * i : 0xe00 + 4 * (i - 256));
		if (!prof_mapped(e) || !prof_mapped(e + 11))
			continue;
		if (ReadMacInt16(e) != 0xaafe) {
			m68.push_back(std::make_pair(e, trap));
			continue;
		}
		const int n = ReadMacInt16(e + 10) + 1;			// routineCount: index of the last record
		for (int r = 0; r < n && r < 64; r++) {
			const uint32 rr = e + 12 + 20 * r;
			if (!prof_mapped(rr + 19) || ReadMacInt8(rr + 5) != 1)	// ISA: 1 = PowerPC
				continue;
			const uint16 flags = ReadMacInt16(rr + 6);
			if (flags & 0x22)							// not prepared yet, or an index
				continue;
			const uint32 tv = ReadMacInt32(rr + 8) + (flags & 1 ? e : 0);	// relative to the descriptor
			if (prof_mapped(tv) && prof_mapped(ReadMacInt32(tv)))
				ppc.push_back(std::make_pair(ReadMacInt32(tv), trap));
		}
	}
	for (int k = 0; k < 2; k++) {
		std::vector<std::pair<uint32, uint16> > &v = k ? m68 : ppc;
		std::sort(v.begin(), v.end());
		std::vector<std::pair<uint32, uint16> > u;
		for (size_t i = 0; i < v.size(); i++) {
			if (!u.empty() && u.back().first == v[i].first) {
				if (!prof_is_qd_trap(v[i].second))
					u.back().second = v[i].second;
			} else
				u.push_back(v[i]);
		}
		v.swap(u);
	}
}

static void prof_qd_share(FILE *f, const prof_tally *t, uint64 tot)
{
	std::vector<std::pair<uint32, uint16> > ppc, m68;
	prof_trap_entries(ppc, m68);
	if (ppc.empty() && m68.empty())
		return;
	std::unordered_map<uint32, uint64> per;				// trap -> samples
	uint64 qd[2] = { 0, 0 };
	for (int k = 0; k < 2; k++) {
		const std::vector<std::pair<uint32, uint16> > &v = k ? m68 : ppc;
		const std::unordered_map<uint32, uint32> &hot = k ? t->hot68 : t->hotppc;
		for (std::unordered_map<uint32, uint32>::const_iterator h = hot.begin(); h != hot.end(); ++h) {
			std::vector<std::pair<uint32, uint16> >::const_iterator it =
				std::upper_bound(v.begin(), v.end(), std::make_pair(h->first, (uint16)0xffff));
			if (it == v.begin())
				continue;
			--it;
			if (h->first - it->first < 0x10000 && prof_is_qd_trap(it->second)) {
				qd[k] += h->second;
				per[it->second] += h->second;
			}
		}
	}
	const uint64 busy = tot - t->n[P_IDLE];
	if (!busy)
		return;
	fprintf(f, "  QuickDraw (its routines in the trap tables, nearest entry): %.1f %% of the busy time"
			" (PowerPC %.1f %%, 68k %.1f %%%s)\n", 100.0 * (qd[0] + qd[1]) / busy, 100.0 * qd[0] / busy,
			100.0 * qd[1] / busy, t->m68[1] + t->m68[2] ? "; 68k translated by the DR not counted" : "");
	std::vector<std::pair<uint64, uint32> > top;
	for (std::unordered_map<uint32, uint64>::const_iterator i = per.begin(); i != per.end(); ++i)
		top.push_back(std::make_pair(i->second, i->first));
	std::sort(top.rbegin(), top.rend());
	if (top.empty())
		return;
	std::string line;
	for (size_t i = 0; i < top.size() && i < 8; i++) {
		char b[64];
		const char *nm = prof_qd_name((uint16)top[i].second);
		snprintf(b, sizeof(b), "%s%s%s%04X %.1f %%", i ? ", " : "", nm, *nm ? " " : "trap ", top[i].second,
				 100.0 * top[i].first / busy);
		line += b;
	}
	fprintf(f, "      most: %s\n", line.c_str());
}

void prof_report(FILE *f, const char *title, const prof_tally *t)
{
	uint64 tot = 0;
	for (int i = 0; i < P_N; i++)
		tot += t->n[i];
	fprintf(f, "\n%s: %llu samples\n", title, (unsigned long long)tot);
	if (!tot)
		return;
#define PCT(x) (100.0 * (double)(x) / (double)tot)
	fprintf(f, "  idle (Mac OS waiting for you)              %5.1f %%\n", PCT(t->n[P_IDLE]));
	fprintf(f, "  68k code, Mac OS 68k emulator              %5.1f %%   <- direct-68k\n", PCT(t->n[P_68K]));
	if (t->n[P_68K]) {
		const double n68 = (double)t->n[P_68K];
		fprintf(f, "      interpretive emulator %.0f %%, DR translated code %.0f %%, DR emulator itself %.0f %%,\n"
				   "      other PowerPC code in 68k mode %.0f %%\n",
				100.0 * t->m68[0] / n68, 100.0 * t->m68[1] / n68, 100.0 * t->m68[2] / n68, 100.0 * t->m68[3] / n68);
	}
	fprintf(f, "  PowerPC code                               %5.1f %%\n", PCT(t->n[P_PPC]));
	if (t->insns > 0)
		fprintf(f, "      FPU instructions %.1f %%, AltiVec %.1f %% of it   <- fpu-to-fpu, altivec-to-mmx\n",
				100.0 * t->fpu / t->insns, 100.0 * t->vec / t->insns);
	fprintf(f, "  SheepShaver routines (disk, network, video) %5.1f %%\n", PCT(t->n[P_HOST]));
	if (t->n[P_JIT])
		fprintf(f, "  JIT compiling or discarding code           %5.1f %%   <- tiered JIT\n", PCT(t->n[P_JIT]));
	prof_qd_share(f, t, tot);
#undef PCT
	if (t->n[P_68K])
		prof_hot(f, "hottest 68k code (68k address, share of 68k time):", t->hot68, t->n[P_68K], 0, &t->hot68fine);
	if (!t->m68nat.empty())
		prof_hot(f, "PowerPC code run in 68k mode outside the 68k emulator (share of 68k time):", t->m68nat, t->n[P_68K], 1);
	if (t->n[P_PPC])
		prof_hot(f, "hottest PowerPC code (address, share of PowerPC time):", t->hotppc, t->n[P_PPC], 1);
	if (t->n[P_HOST])
		prof_hot(f, "SheepShaver routines (share of their time):", t->host, t->n[P_HOST], 2);
	if (!t->inval.empty()) {
		// Pages whose compiled code was dropped most often, and who asked:
		// "Mac OS" = MakeExecutable/FlushCodeCache, "icbi" = the code itself
		std::vector<std::pair<uint32, uint32> > v(t->inval.begin(), t->inval.end());
		std::sort(v.begin(), v.end(), [](const std::pair<uint32, uint32> &a, const std::pair<uint32, uint32> &b) { return a.second > b.second; });
		uint64 all = 0, os = 0;
		for (size_t i = 0; i < v.size(); i++) {
			all += v[i].second;
			if (v[i].first & 1) os += v[i].second;
		}
		fprintf(f, "  code invalidations: %llu (asked by Mac OS %.0f %%, by icbi %.0f %%); most hit pages:\n",
				(unsigned long long)all, 100.0 * os / all, 100.0 * (all - os) / all);
		for (size_t i = 0; i < v.size() && i < 10; i++) {
			const uint32 a = v[i].first & ~(uint32)4095;
			char where[32] = "";
			if ((a - ROMBase) < ROM_AREA_SIZE)
				snprintf(where, sizeof(where), " (ROM+%06x)", a - ROMBase);
			fprintf(f, "    %08x%-13s %6u  %s\n", a, where, v[i].second, (v[i].first & 1) ? "Mac OS" : "icbi");
		}
		if (prof_inval_unplaced)				// r75: storms fill the ring between two samples
			fprintf(f, "    (%llu more came faster than the profiler takes them, 1,024 per 2 ms: in no page above;\n"
					   "    the per-second figures count them)\n", (unsigned long long)prof_inval_unplaced);
	}
}
}

static void prof_start(void)
{
	if (!PrefsFindBool("profile") && !PrefsFindBool("profilenext"))
		return;
	if (PrefsFindBool("profilenext")) {			// once: off again for the next start
		PrefsReplaceBool("profilenext", false);
		SavePrefs();
	}
	prof_on = true;
#if PPC_ENABLE_JIT
	prof_jit = PrefsFindBool("jit");
#endif
	prof_set_idlewait = PrefsFindBool("idlewait");
	prof_set_jitthreshold = PrefsFindInt32("jitthreshold");
	prof_note_disks();
	// called by init_emul_ppc, on the thread that then runs emul_ppc
#ifdef _WIN32
	prof_emu_known = DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(),
									 &prof_emu_handle, 0, FALSE, DUPLICATE_SAME_ACCESS) != 0;
#else
	prof_emu_thread = pthread_self();
	prof_emu_known = true;
#if defined(__linux__)
	prof_emu_tid = (pid_t)syscall(SYS_gettid);
#endif
#endif
	const char *ts = getenv("SSS_PROFILE_SECONDS");
	if (ts)
		prof_test_secs = atof(ts);
	prof_all = new prof_tally;
	prof_work = new prof_tally;
	prof_slices = new std::vector<std::vector<uint32> >;
	boot_tl = new boot_tl_t();					// zeroed
	boot_tl->last = -1;
	boot_tl->end_t = -1;
	boot_tl_hot[0] = new std::unordered_map<uint32, uint32>;
	boot_tl_hot[1] = new std::unordered_map<uint32, uint32>;
	prof_slice_hot[0] = new std::unordered_map<uint32, uint32>;
	prof_slice_hot[1] = new std::unordered_map<uint32, uint32>;
	prof_slice_top = new std::vector<uint32>;
	prof_thr = new std::thread(prof_loop);
}

static void prof_stop(void)
{
	if (!prof_on)
		return;
	prof_on = false;
	prof_quit = true;
	prof_thr->join();
	delete prof_thr;
	prof_write();
}

// Which computer a profile comes from: a short name for the file name (host
// name, letters, digits and - only); the line for the header (system, model,
// processor) is host_desc.h's: files need no renaming (Alex, 4 Dec)
static std::string prof_host_name(void)
{
	char h[256] = "";
#ifdef _WIN32
	DWORD n = sizeof(h);
	if (!GetComputerNameA(h, &n))
		h[0] = 0;
#else
	if (gethostname(h, sizeof(h) - 1) != 0)
		h[0] = 0;
#endif
	std::string s;
	for (const char *p = h; *p && *p != '.' && s.size() < 24; p++)
		if (isalnum((unsigned char)*p) || *p == '-')
			s += *p;
	return s.empty() ? "computer" : s;
}

// The shared folder (the "UNIX" disk in Mac OS) if it is a folder we may
// write in and not the whole disk, else as before: Linux $HOME, macOS and
// Windows the current folder (next to the app)
static std::string prof_shared_folder(void)
{
	const char *x = PrefsFindString("extfs");
	if (x && *x && strcmp(x, "/") != 0) {
		struct stat st;
		if (stat(x, &st) == 0 && S_ISDIR(st.st_mode) && access(x, W_OK) == 0)
			return std::string(x) + "/";
	}
	return "";
}

// Its "debug" folder (0.1.56, GitHub issue #6: profiles piled up in the
// shared folder): created when missing; "" if it cannot be
static std::string prof_debug_folder(void)
{
	std::string s = prof_shared_folder();
	if (s.empty())
		return "";
	s += "debug";
	struct stat st;
	if (stat(s.c_str(), &st) != 0) {
#ifdef _WIN32
		mkdir(s.c_str());
#else
		mkdir(s.c_str(), 0777);
#endif
	}
	if (stat(s.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
		return "";
	return s + "/";
}

// At start, before Mac OS sees the shared folder: profiles and ShapeShift
// Probe results left at its top go into "debug" (with their "._" file, if
// any). Nothing is replaced: a name already in "debug" stays where it is.
void SortDebugFiles(void)
{
	const std::string top = prof_shared_folder();
	if (top.empty())
		return;
	DIR *d = opendir(top.c_str());
	if (!d)
		return;
	std::vector<std::string> names;
	while (struct dirent *de = readdir(d)) {
		const char *n = de->d_name;
		const size_t l = strlen(n);
		bool profile = strncmp(n, "ShapeShiftShaver-", 17) == 0 && strstr(n, "-profile-") != NULL &&
					   l > 4 && strcmp(n + l - 4, ".txt") == 0;
		// "SSS<version>-<machine>-<YYMMDDHHMM>.txt" (r68), "SSS-<version>-<host>-<YYMMDDHHMMSS>.txt" (before)
		for (size_t digits = 10; !profile && digits <= 12; digits += 2)
			if (l > digits + 8 && strncmp(n, "SSS", 3) == 0 && strcmp(n + l - 4, ".txt") == 0 && n[l - 5 - digits] == '-') {
				profile = true;
				for (size_t i = l - 4 - digits; i < l - 4; i++)
					if (!isdigit((unsigned char)n[i]))
						profile = false;
			}
		// "Probe MMDD-HHMMSS.txt", as ShapeShift Probe names its results
		bool probe = l == 21 && strncmp(n, "Probe ", 6) == 0 && n[10] == '-' && strcmp(n + 17, ".txt") == 0;
		for (int i = 6; probe && i < 17; i++)
			if (i != 10 && !isdigit((unsigned char)n[i]))
				probe = false;
		if (profile || probe)
			names.push_back(n);
	}
	closedir(d);
	if (names.empty())
		return;
	const std::string dbg = prof_debug_folder();
	if (dbg.empty())
		return;
	for (const std::string &n : names) {
		struct stat st;
		if (stat((dbg + n).c_str(), &st) == 0)
			continue;
		if (rename((top + n).c_str(), (dbg + n).c_str()) == 0 && stat((top + "._" + n).c_str(), &st) == 0 &&
			stat((dbg + "._" + n).c_str(), &st) != 0)
			rename((top + "._" + n).c_str(), (dbg + "._" + n).c_str());
	}
}

static std::string prof_folder(void)
{
	std::string x = prof_debug_folder();
	if (x.empty())
		x = prof_shared_folder();
	if (!x.empty())
		return x;
#if defined(__linux__) || defined(__HAIKU__)
	const char *home = getenv("HOME");
	if (home && *home)
		return std::string(home) + "/";
#endif
	return "";
}

#ifdef _WIN32
// Nobody reads what a program started by a click says on Windows. Kept next to
// the profiles, for this start and the one before (r85: with the common engine
// the program ended at once, and nothing told why)
static bool messages_kept;
void KeepMessages(void)
{
	if (!PrefsFindBool("profile") || _fileno(stderr) >= 0)	// (started from a terminal: somebody reads)
		return;
	const std::string now = prof_folder() + "SSS-messages.txt", before = prof_folder() + "SSS-messages-before.txt";
	remove(before.c_str());
	rename(now.c_str(), before.c_str());
	messages_kept = freopen(now.c_str(), "a", stdout) && freopen(now.c_str(), "a", stderr);
	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	const time_t t = time(NULL);
	printf("ShapeShiftShaver " SSS_VERSION ", %s", ctime(&t));
}
static void messages_check(void)				// every 2 minutes: a program in trouble may say too much
{
	if (messages_kept && _filelengthi64(_fileno(stderr)) > 1 << 20)
		messages_kept = freopen("NUL", "w", stdout) && freopen("NUL", "w", stderr) && false;
}
#endif

static void prof_write(void)
{
#ifdef _WIN32
	messages_check();
#endif
	// one file per session, rewritten by each write (every 2 minutes, on a
	// stuck stretch, at the end): named after the first write
	static std::string path;
	const time_t now = time(NULL);
	if (path.empty()) {
		// "SSS<version>-<machine>-<YYMMDDHHMM>.txt", "SSSr68-mini12tde-2612191839.txt":
		// at most 31 characters, as Mac OS 9 shows the file in the UNIX folder
		// (Alex, 18 and 19 Dec). <machine> = model and host system
		// (host_machine_label), cut to fit; the host name and the rest are in
		// the file's first lines. A name already taken (two starts in the same
		// minute): the next minute's.
		std::string label = host_machine_label();
		const int room = 31 - (int)(strlen("SSS" SSS_VERSION "--") + 10 + 4);
		label = label.substr(0, room > 0 ? room : 0);
		for (int i = 0; i < 10; i++) {
			char stamp[32];
			const time_t tt = now + 60 * i;
			strftime(stamp, sizeof(stamp), "%y%m%d%H%M", localtime(&tt));
			path = prof_folder() + "SSS" SSS_VERSION "-" + label + "-" + stamp + ".txt";
			struct stat st;
			if (stat(path.c_str(), &st) != 0)
				break;
		}
	}
	FILE *f = fopen(path.c_str(), "w");
	if (!f) {
		printf("Profile: cannot write %s\n", path.c_str());
		return;
	}
	fprintf(f, "ShapeShiftShaver " SSS_VERSION " profile, %s", ctime(&now));
	fprintf(f, "Computer: %s, host name %s (%s): %s\n", host_machine_label().c_str(), prof_host_name().c_str(), host_os_arch(), host_desc().c_str());
#ifdef __APPLE__
	{	// a just-downloaded copy that macOS runs from a hidden folder (0.1.28)
		extern bool app_is_translocated();
		extern const char *app_borrowed_folder();
		if (app_is_translocated())
			fprintf(f, "App: a just-downloaded copy run by macOS from a hidden folder; ROM and disks %s%s\n",
					app_borrowed_folder() ? "taken from the previous copy's folder: " : "looked for next to it",
					app_borrowed_folder() ? app_borrowed_folder() : "");
	}
#endif
	fprintf(f, "Engine: %s. Sampled every 2 ms (20 ms while idle) for %.0f s.\n", engine_name(prof_jit), prof_secs);
	{	// Mac OS's 68k emulator: which one (setting jit68k; EmulatorData+0xa00 = DR entry when on)
		const uint32 hook = ReadMacInt32(KernelDataAddr + 0x1a00);
		fprintf(f, "68k emulator: %s\n", !DREmulatorReady ? (DRRequested ?
					"interpretive (setting \"68k DR emulator\" on, but its memory areas were refused at start)" :
					"interpretive (setting \"68k DR emulator\" off)") :
				(hook - DR_EMULATOR_BASE) < DR_EMULATOR_SIZE ? "DR, Apple's translating one (setting on)" :
				"interpretive (setting on, but Mac OS has not switched the DR on)");
		if (DREmulatorReady) {			// 0.1.25: its state (it crashed on Intel Macs only)
			const uint32 ed = KernelDataAddr + 0x1000;		// EmulatorData
			fprintf(f, "    DR state %08x; cache %08x, %x bytes as Mac OS set them (ShapeShiftShaver's: %08x, %x);\n"
					   "    PRAM byte B1 %02x; control words b00 %08x b04 %08x b78 %08x b7c %08x b80 %08x b84 %08x b88 %08x\n",
					ReadMacInt32(ed + 0x7a0), ReadMacInt32(ed + 0x7c0), ReadMacInt32(ed + 0x7c4),
					(uint32)DR_CACHE_BASE, DR_CACHE_SIZE, XPRAM[0x1300 + 0xb1], ReadMacInt32(ed + 0xb00), ReadMacInt32(ed + 0xb04),
					ReadMacInt32(ed + 0xb78), ReadMacInt32(ed + 0xb7c), ReadMacInt32(ed + 0xb80),
					ReadMacInt32(ed + 0xb84), ReadMacInt32(ed + 0xb88));
			fprintf(f, "    its translations were dropped and begun again %u times: %u with the cache full, %u before\n"
					   "      (Mac OS said that 68k code had changed; %u KB in use then, on average); %u KB of %u in use now\n",
					dr_refill_full + dr_refill_early, dr_refill_full, dr_refill_early,
					dr_refill_early ? dr_fill_early_sum / dr_refill_early : 0, dr_fill_last >> 10,
					(ReadMacInt32(ed + 0xb0c) - ReadMacInt32(ed + 0xb08)) >> 10);
			if (ReadMacInt32(ed + 0xb90))
				fprintf(f, "    its map of translated code: %u KB at %08x, for Mac memory below %08x%s\n",
						ReadMacInt32(ed + 0xb94) >> 5, ReadMacInt32(ed + 0xb90), ReadMacInt32(ed + 0xb98) + 1,
						DRCodeMapTop ? " (setting jit68kmap)" : "");
			else
				fprintf(f, "    its map of translated code: none (%s): any memory moved may drop translations\n",
						!PrefsFindBool("jit68kmap") ? "setting jit68kmap off" :
						DRCodeMapTop ? "it does not fit in the cache" : "place not found in this ROM");
			fprintf(f, "    memory just after its cache (%08x): %s\n", (uint32)(DR_CACHE_BASE + DR_CACHE_SIZE),
					mac_readable(DR_CACHE_BASE + DR_CACHE_SIZE) ? "present (another part of the program: the cache must not grow there)" : "none");
#if defined(__APPLE__) && defined(__x86_64__) || defined(SSS_NOZERO)
			fprintf(f, "    host memory at kernel data's address (%08x; kept apart here): %s\n",
					(uint32)KERNEL_DATA_BASE, host_readable((const void *)(uintptr)KERNEL_DATA_BASE) ?
					"present: an access there that misses the redirection reaches other memory" :
					"none (a missed access faults and is redirected)");
#endif
		}
	}
	fprintf(f, "ROM: %s\n", ROMDescription());
	if (SystemCrashPC)						// 0.1.29: a kernel crash ends the session with a message
		fprintf(f, "      kernel crash watch at ROM+%06x\n", SystemCrashPC - ROMBase);
	else
		fprintf(f, "      kernel crash watch: not found in this ROM (a kernel crash freezes the window)\n");
	fprintf(f, "      68k crash notes (illegal, F-line instructions): %s\n",	// 0.1.32
			ExcNotePlaces ? "on" : "not found in this ROM");
	fprintf(f, "      Mac OS's 1 s wait for USB devices at start: %s\n",		// 0.1.55
			QuickStartPatched ? "taken out (quick start)" :
			PrefsFindBool("quickstart") ? "kept (not found in this ROM)" : "kept (quick start off)");
	if (FMScanPlaces)														// 0.1.55
		fprintf(f, "File Manager disk-cache searches: by this computer (%u loops), %llu searches, %.0f blocks looked at each\n",
				FMScanPlaces, (unsigned long long)FMScanCalls, FMScanCalls ? (double)FMScanSteps / FMScanCalls : 0.0);
	else
		fprintf(f, "File Manager disk-cache searches: Mac OS's own (%s)\n", !PrefsFindBool("fastcachescan") ? "setting off" :
				boot_mark_s(BM_DRIVERS) < 0 ? "Mac OS not started yet" : "not found in this System");
	fprintf(f, "Mac memory: RAM at %08x (%u MB), ROM at %08x%s\n", RAMBase, RAMSize >> 20, ROMBase,
			RAMBase ? " (a real Mac has RAM from 0)" : "");
	{
		double now_mb, peak_mb;
		prof_host_memory(&now_mb, &peak_mb);
		if (peak_mb > 0)
			fprintf(f, "            this computer's memory used by ShapeShiftShaver: %.0f MB now, %.0f MB at most\n"
					   "            (only what is used counts: Mac RAM that Mac OS never touched costs nothing)\n",
					now_mb, peak_mb);
	}
	{	// 0.1.30: the same line as in the settings windows
		char a0[200], a0cmd[200];
		Address0State(a0, sizeof(a0), a0cmd, sizeof(a0cmd));
		fprintf(f, "            %s\n", a0);
	}
	fprintf(f, "Settings: idlewait %s, jitthreshold %d, ramsize %d MB\n",	// what this run used
			prof_set_idlewait ? "true (sleep when Mac OS is idle)" : "false (never sleep: idle not measured)",
			prof_set_jitthreshold, RAMSize >> 20);
	fprintf(f, "Settings file: %s; disks: %s\n",
			prof_vmdir_name[0] ? prof_vmdir_name : "the default one (no .sheepvm)", prof_disks_desc);
	{
		extern void ExtFSProfile(char *out, size_t size);	// r83 (numbers only, no names)
		char t[512];
		ExtFSProfile(t, sizeof(t));
		fprintf(f, "Shared folder: %s\n", t);
	}
	prof_time_zone(f);
	prof_pram(f);
	fprintf(f, "Screen: %s\n        %s\n", video_renderer_desc[0] ? video_renderer_desc : "(renderer unknown)",
			video_scale_desc[0] ? video_scale_desc : "(nothing drawn)");
	if (video_scale_full_desc[0] && strcmp(video_scale_full_desc, video_scale_desc))	// 0.1.40
		fprintf(f, "        in full screen: %s\n", video_scale_full_desc);
	if (video_scaling_setting[0])
		fprintf(f, "        %s\n", video_scaling_setting);
	{	// 0.1.35: Mac OS's own size requests (video.cpp cscSwitchMode)
		extern uint32 video_asks_refused, video_ask_w, video_ask_h, video_switches, video_switch_w, video_switch_h;
		if (video_asks_refused)
			fprintf(f, "        Mac OS asked %u time(s) for another size before any click or key press after\n"
					   "        start-up (first %ux%u: its last choice in Monitors): kept the settings' size\n",
					video_asks_refused, video_ask_w, video_ask_h);
		if (video_switches)
			fprintf(f, "        size changed %u time(s) on Mac OS's request after a click or key press (last %ux%u)\n",
					video_switches, video_switch_w, video_switch_h);
	}
	{	// 0.1.26: pacing. A tick = 1/60 s; "in a run" = less than 100 ms apart
		uint32 p[4], v[4], pn = 0, vn = 0;
		for (int i = 0; i < 4; i++) {
			pn += p[i] = prof_present_gaps[i];
			vn += v[i] = prof_vbl_gaps[i];
		}
		if (pn)
			fprintf(f, "        updates in a run: %u, %.0f %% one tick apart, %.0f %% two, %.0f %% three or more"
					   " (%.0f %% closer)\n", pn, 100.0 * p[1] / pn, 100.0 * p[2] / pn, 100.0 * p[3] / pn, 100.0 * p[0] / pn);
		if (vn)
			fprintf(f, "        Mac OS VBLs: %u, %.0f %% one tick apart, %.0f %% two, %.0f %% three or more (%.0f %% closer);"
					   " in step with them (framesync): %s\n", vn, 100.0 * v[1] / vn, 100.0 * v[2] / vn, 100.0 * v[3] / vn,
					100.0 * v[0] / vn, PrefsFindBool("framesync") ? "on" : "off");
		{	// screen at rest (0.1.57, video_sdl2.cpp): comparisons skipped while nothing changes
			extern uint32 video_compares_done, video_compares_skipped;
			const uint32 cd = video_compares_done, cs = video_compares_skipped;
			if (cd + cs)
				fprintf(f, "        screen compared at %.0f %% of Mac OS's VBLs (%s)\n", 100.0 * cd / (cd + cs),
						PrefsFindBool("idlenaps") ? "screen at rest: every 3rd after 1 s without a change, every 6th after 10 s"
												 : "at every VBL: setting idlenaps off");
			// 0.1.66: what the comparisons and the display cost (a bigger screen
			// must only cost where it changes)
			extern uint64 video_compare_us, video_compare_bytes, video_boxes_compared, video_boxes_rested;
			extern uint64 video_upload_us, video_upload_bytes, video_upload_rects, video_uploads;
			const uint64 bx = video_boxes_compared + video_boxes_rested;
			if (cd)
				fprintf(f, "        each comparison (redraw thread): %.2f ms, %.1f MB read; boxes at rest left out: %.0f %%\n",
						video_compare_us / 1000.0 / cd, video_compare_bytes / 1048576.0 / cd,
						bx ? 100.0 * video_boxes_rested / bx : 0.0);
			if (video_uploads)
				fprintf(f, "        each update sent to the display (emulator thread): %.2f MB in %.1f piece(s), %.2f ms\n",
						video_upload_bytes / 1048576.0 / video_uploads, (double)video_upload_rects / video_uploads,
						video_upload_us / 1000.0 / video_uploads);
			// 0.1.67: pictures this computer really showed, second by second
			extern uint32 video_pic_secs[5], video_pic_most;
			const uint32 *ps = video_pic_secs;
			if (ps[0] + ps[1] + ps[2] + ps[3] + ps[4])
				fprintf(f, "        pictures shown by this computer, seconds with 1-5: %u, 6-12: %u, 13-20: %u, 21-40: %u, 41 or more: %u;"
						   " most in one second: %u\n", ps[0], ps[1], ps[2], ps[3], ps[4], video_pic_most);
		}
		// frames in which the mouse moved with its button held: how many showed a change
		// (a window drag's real frame rate; 60 when Mac OS draws each step within a frame)
		const uint32 dv = prof_drag_vbls, du = prof_drag_updates;
		if (dv >= 30)
			fprintf(f, "        dragging (button held, mouse moving): %.1f s, %.0f %% of those frames showed a change"
					   " = %.0f pictures per second\n", dv / 60.15, 100.0 * du / dv, 60.15 * du / dv);
		if (prof_unseen_updates)
			fprintf(f, "        window minimized, hidden or covered: %u update(s) not drawn then (drawn when it showed again)\n",
					(unsigned)prof_unseen_updates);
		if (prof_ovl_gestures)
			fprintf(f, "        windows dragged as a picture shown by the host ('SSSw', UX fixer): %u; pictures removed by the 2 s watchdog: %u\n",
					(unsigned)prof_ovl_gestures, (unsigned)prof_ovl_watchdog);
		if (prof_show_photos)				// r80, version 2: Expose
			fprintf(f, "        windows shown small by the host ('SSSw' 2, UX fixer): %u show(s), %u at most in one, drawn %u times,"
					" %.2f ms each; pictures taken: %u, dropped for want of room: %u\n",
					(unsigned)prof_show_shows, (unsigned)prof_show_most, (unsigned)prof_show_draws,
					prof_show_draws ? prof_show_draw_us / 1000.0 / prof_show_draws : 0.0, (unsigned)prof_show_photos, (unsigned)prof_show_dropped);
		if (prof_top_clicks)
			fprintf(f, "        full screen: %u click(s) on the first line of points\n", (unsigned)prof_top_clicks);
		if (video_top_note[0])
			fprintf(f, "        full screen: macOS's own window over the top edge (%s): told to let the mouse through\n",
					video_top_note);
#ifdef __APPLE__
		if (video_top_note[0])				// (it was in full screen)
			fprintf(f, "        full screen: %u press(es) against an edge kept by macOS, told to Mac OS from here (the last one at %.3f, %.3f)\n",
					(unsigned)prof_kept_presses, prof_kept_x, prof_kept_y);
		if (prof_host_arrow_fixes)
			fprintf(f, "        macOS's arrow was over the window with the Mac's pointer %u time(s): put away\n",
					(unsigned)prof_host_arrow_fixes);
#endif
	}
	prof_quickdraw(f);
	{
		extern void RaveProfile(FILE *f);	// r72: the 3D engine (rave/rave_host.cpp); silent when off
		RaveProfile(f);
		extern void GLGuestProfile(FILE *f);	// r87: Mac OS's own OpenGL (rave/gl_guest.cpp); silent when off
		GLGuestProfile(f);
	}
	prof_blockmove(f);
	prof_time_manager(f);
	{
		std::string hc = prof_host_cpu();
		if (!hc.empty())
			fprintf(f, "Processor clock: %s\n", hc.c_str());
	}
	if (ppc_fp_env_repairs)
		fprintf(f, "Host FPU settings: changed by host code and repaired %u times (last seen %08x %04x)\n",
				ppc_fp_env_repairs, ppc_fp_env_bad[0], ppc_fp_env_bad[1]);
	else
		fprintf(f, "Host FPU settings: never changed by host code\n");
	{	// Mac OS's clock (Ticks) moves at each 60 Hz interrupt it gets; a tick
		// that comes while it is in an interrupt waits for it (0.1.44); one
		// still waiting when the next comes is lost and the Mac clock falls behind
		const uint32 trig = TickStats[0], in_irq = TickStats[1], waiting = TickStats[2], served = TickStats[3],
					 late = TickStats[4];
		if (trig)
			fprintf(f, "Mac OS clock ticks (60/s): %u, %.1f %% reached Mac OS; %.1f %% came while Mac OS was in\n"
					   "      an interrupt and waited for it (late, not lost); lost %.1f %% (Mac OS still in an\n"
					   "      interrupt), %.1f %% (previous tick still waiting)\n",
					trig, 100.0 * served / trig, 100.0 * late / trig, 100.0 * in_irq / trig, 100.0 * waiting / trig);
		if (TickStats[5])	// 0.1.56: lost ticks given back to Mac OS's clock
			fprintf(f, "      %u lost ticks given back to Mac OS's clock at its next tick: TickCount keeps real time\n",
					(uint32)TickStats[5]);
		extern uint64 tick_gap_max_us, tick_gap_end_us;	// emul_op.cpp, 0.1.57
		extern uint32 tick_gaps_long;
		if (tick_gap_max_us)
			fprintf(f, "      longest time between two ticks Mac OS took (after start-up): %.0f ms, ending at %.1f s;\n"
					   "      %u longer than 200 ms (Mac OS in a long interrupt, or the emulator stopped)\n",
					tick_gap_max_us / 1000.0, tick_gap_end_us > prof_t0_us ? (tick_gap_end_us - prof_t0_us) / 1e6 : 0.0,
					tick_gaps_long);
	}
	// 0.1.29 + 0.1.35: see HandleInterrupt
	fprintf(f, "Interrupts handed to Mac OS's kernel while native code ran: %u (each one switches it\n"
			   "      to its 68k emulator)", (uint32)irq_kernel_count);
	if (irq_nested_count)
		fprintf(f, "; %u waited until the previous one was done", (uint32)irq_nested_count);
	fprintf(f, "\n");
	if (irq_held_count)
		fprintf(f, "      held back %u time(s): the kernel said its 68k emulator ran while ShapeShiftShaver's\n"
				   "      run mode said native code (the kernel would have stopped Mac OS); first at %.0f s,\n"
				   "      pc %08x lr %08x (r24 %08x), kernel flags %08x; longest wait %.1f s\n",
				(uint32)irq_held_count, irq_held_t0, irq_held_pc, irq_held_lr, irq_held_68k, irq_held_flags,
				irq_held_run_max);
	if (xret_count) {
		char own[40];
		if (xret_owner)
			snprintf(own, sizeof(own), "loop %u", xret_owner);
		fprintf(f, "Nested runs ended out of order: %u (the kernel resumed interrupted code in the wrong\n"
				   "      order); first at %.1f s: return point %08x hit, %08x expected (loop %u), the one hit\n"
				   "      belongs to %s; run mode %s\n", xret_count, xret_t, xret_hit, xret_want, xret_depth,
				xret_owner ? own : "no running loop (freed)", prof_mode_name(xret_mode));
	} else
		fprintf(f, "Nested runs ended out of order: none\n");
	// 0.1.37: the kernel's record of the running context (see kernel_native_current)
	if (x68n_count)
		fprintf(f, "68k code run by ShapeShiftShaver while Mac OS's kernel had native code running: %u\n"
				   "      time(s), made safe; first at %.1f s, from %s %u, 68k code at %08x, run mode %s\n",
				x68n_count, x68n_t, x68n_op >= PROF_NATIVE_OP ? "NATIVE_OP" : "EMUL_OP",
				x68n_op >= PROF_NATIVE_OP ? x68n_op - PROF_NATIVE_OP : x68n_op, x68n_entry, prof_mode_name(x68n_mode));
	if (kself_count)
		fprintf(f, "Mac OS's kernel asked to switch to the context already running: %u time(s), set right\n"
				   "      (it would have frozen Mac OS); first at %.1f s, 68k pc %08x, return %08x,\n"
				   "      kernel flags %08x, run mode %s\n",
				kself_count, kself_t, kself_r24, kself_lr, kself_flags, prof_mode_name(kself_mode));
	if (recfix_count)
		fprintf(f, "Kernel's record said native code ran while its 68k emulator did: %u time(s), set right\n"
				   "      at a clock tick; first at %.1f s, pc %08x, run mode %s\n", recfix_count, recfix_t,
				recfix_pc, prof_mode_name(recfix_mode));
	if (!x68n_count && !kself_count && !recfix_count)
		fprintf(f, "Kernel's record of the running context: always right where checked\n");
	static const char *kbook_what[3] = {
		"run mode native, but the kernel says its 68k emulator runs",
		"run mode 68k, but the kernel says native code runs",
		"the kernel's current context and its own flag disagree" };
	for (int i = 0; i < 3; i++) {
		const kbook_t &k = kbook[i];
		if (!k.n)
			continue;
		fprintf(f, "Kernel record wrong (%s): %u time(s), first at %.1f s\n"
				   "      pc %08x lr %08x r24 %08x mode %s flags %08x enables %08x\n"
				   "      current context %08x (saved pc %08x lr %08x), emulator's %08x (saved pc %08x)\n",
				kbook_what[i], k.n, k.t, k.pc, k.lr, k.r24, prof_mode_name(k.mode), k.flags, k.enables,
				k.cp, k.cp_pc, k.cp_lr, k.scp, k.scp_pc);
	}
	if (kbook_log_n) {
		static const char *what[7] = { "68k level posted", "native: to the kernel", "native: waited (nested)",
			"native: held back", "native: in the kernel", "EMUL_OP: 68k routine run", "EMUL_OP: masked" };
		fprintf(f, "      the interrupts just before (time, decision, run mode, pc, 68k pc, kernel flags,\n"
				   "      nesting depth, the kernel's current context is the emulator's):\n");
		for (int i = 0; i < kbook_log_n; i++) {
			const irq_log_t &e = kbook_log[i];
			fprintf(f, "        %9.3f s  %-24s %-8s %08x %08x %08x %u %s\n", e.t, e.what < 7 ? what[e.what] : "?",
					prof_mode_name(e.mode), e.pc, e.r24, e.flags, e.depth, e.sys ? "yes" : "no");
		}
	}
	if (prof_paused_s >= 0.5)
		fprintf(f, "Mac OS paused %.0f s while the Settings window was open (Mac OS waits until it closes;\n"
				   "      counted as idle below, its clock ticks not counted as lost)\n", prof_paused_s);
	if (prof_box_n || prof_box_open) {		// 0.1.47
		fprintf(f, "ShapeShiftShaver's message boxes: %u (Mac OS waits for their button: %.0f s in all,\n"
				   "      counted as idle below; full screen is left while one is open)\n",
				prof_box_n + (prof_box_open ? 1 : 0), prof_box_paused_s);
		const uint32 shown = std::min<uint32>(prof_box_n + (prof_box_open ? 1 : 0), sizeof(prof_boxes) / sizeof(prof_boxes[0]));
		for (uint32 i = 0; i < shown; i++) {
			if (prof_boxes[i].secs < 0)
				fprintf(f, "    %7.1f s  still open  %s\n", prof_boxes[i].t, prof_boxes[i].text);
			else
				fprintf(f, "    %7.1f s  open %5.1f s  %s\n", prof_boxes[i].t, prof_boxes[i].secs, prof_boxes[i].text);
		}
	}
#if defined(__APPLE__) && defined(__x86_64__) || defined(SSS_NOZERO)
	fprintf(f, "Low memory and kernel data (kept apart: no address 0 here): %u accesses reached them through a fault\n",
			(uint32)sigsegv_lowmem_emulated);
#endif
	{
		extern uint32 gamma_set_count, gamma_curved_count;	// video.cpp (r74)
		const char *gr = PrefsFindString("gammaramp");
		fprintf(f, "Gamma tables set by programs: %u, %u of them not straight (brighter or darker); "
				   "shown: %s\n", gamma_set_count, gamma_curved_count,
				!gr || !strcmp(gr, "off") ? "no (setting gammaramp off)" :
				!strcmp(gr, "fullscreen") ? "in full screen (setting gammaramp fullscreen)" : "yes (setting gammaramp on)");
		extern void video_gamma_report(FILE *f);			// r82
		video_gamma_report(f);
	}
	fprintf(f, "Sound: host output %s; Mac OS opened the sound component %u times (%u failed), "
			"output device not ready %u times\n", audio_host_status, audio_component_opens,
			audio_component_open_errs, audio_device_errs);	// boot alert "Sound Manager" (0.1.11)
	{	// 0.1.67 (issue 10): the output volume, kept in the PRAM file from one start to the next
		extern uint32 audio_get_main_volume(void);
		extern bool audio_get_main_mute(void);
		fprintf(f, "       Mac OS's output volume: %u %%%s (kept with the PRAM)\n",
				(audio_get_main_volume() & 0xffff) * 100 / 0x100, audio_get_main_mute() ? ", muted" : "");
	}
	// 0.1.34: modifier keys held while Mac OS started, read from the host
	// keyboard itself (Shift = extensions off), seconds after the window opened
	fprintf(f, "Keys held while Mac OS started: %s\n", boot_keys_note[0] ? boot_keys_note : "none");
	{	// 0.1.66: the keyboard settings (Alex's Windows: Ctrl and the Windows key
		// swapped in Windows itself, and modkeys to match)
		const char *mk = PrefsFindString("modkeys");
		const int hk = PrefsFindInt32("hotkey");
#if defined(_WIN32)
		static const char *keys[3] = { "Ctrl", "Alt", "the Windows key" };
#elif defined(__APPLE__)
		static const char *keys[3] = { "Control", "Option", "Command" };
#else
		static const char *keys[3] = { "Ctrl", "Alt", "Super" };
#endif
		char what[120] = "the keyboard map's choice";
#ifdef __linux__
		if (apple_modifier(0) >= 0)
			strcpy(what, "an Apple keyboard: as printed on it");		// host_keyboard.h (r91)
#endif
		if (mk && strlen(mk) == 3) {
			what[0] = 0;
			for (int i = 0; i < 3; i++) {
				const char *m = mk[i] == 'c' ? "Control" : mk[i] == 'o' ? "Option" : mk[i] == 'm' ? "Command" : "?";
				snprintf(what + strlen(what), sizeof(what) - strlen(what), "%s%s gives %s", i ? ", " : "", keys[i], m);
			}
		}
		if (const uint32 b = MacBatteryState())		// a laptop (r91, main.cpp)
			fprintf(f, "Battery, as Mac OS is told: %d %%, %s\n", int((b & 255) * 100 + 254) / 255, b & 0x20000000 ? "on the mains" : "not on the mains");
		fprintf(f, "Keyboard settings: modkeys %s (%s), swap_opt_cmd %s, hotkey %d",
				mk && strlen(mk) == 3 ? mk : "unset", what, PrefsFindBool("swap_opt_cmd") ? "true" : "false", hk ? hk : 1);
#if defined(_WIN32)
		extern const char *WindowsKeyboardNote(void);		// keyboard_windows.cpp (r84)
		fprintf(f, ", reservewindowskey %s;\n      %s", PrefsFindBool("reservewindowskey") ? "true" : "false", WindowsKeyboardNote());
#endif
		fprintf(f, "\n");
	}
#ifdef USE_SDL_VIDEO
	VideoGrabProfile(f);				// r80 (Unreal: was the mouse captured?)
#endif
	// 0.1.55: where a start's seconds go, from the program's start; a
	// settings window open at start is the user's time, taken out at the end
	{
		static const char *what[BM_COUNT] = { "", "settings read", "ROM loaded", "emulator ready",
			"Mac OS starts", "first task-level moment", "first idle moment (desktop ready)" };
		fprintf(f, "Start-up, seconds since the program started:");
		for (int i = BM_PREFS; i < BM_COUNT; i++) {
			const double s = boot_mark_s(i);
			if (s >= 0)
				fprintf(f, "%s %s %.2f", i == BM_PREFS ? "" : ",", what[i], s);
			else
				fprintf(f, "%s %s not reached", i == BM_PREFS ? "" : ",", what[i]);
		}
		fprintf(f, "\n");
		const double u = boot_user_s(), ready = boot_mark_s(BM_IDLE);
		if (u >= 0.05 && ready >= 0)
			fprintf(f, "  a settings window was open %.1f s of it (your time): desktop ready %.2f s after you started Mac OS\n",
					u, ready - u);
		if (AtalkLtlkS >= 0 && AtalkUpS >= AtalkLtlkS)
			fprintf(f, "  AppleTalk took %.1f s of it (from %.1f s): it starts on a LocalTalk printer port that does not exist\n"
					"    here and waits for it; through slirp AppleTalk reaches no other computer. Chooser > AppleTalk\n"
					"    Inactive takes this time out of every start (AppleShare by IP address and LPR printing need no AppleTalk)\n",
					AtalkUpS - AtalkLtlkS, AtalkLtlkS);
		else if (AtalkLtlkS >= 0)
			fprintf(f, "  AppleTalk started at %.1f s and was not up when the profile was written\n", AtalkLtlkS);
		// Half-second timeline of the start (closed half-seconds only: the
		// sampler may still be filling the current one)
		const boot_tl_t &bt = *boot_tl;
		const int n = bt.done ? bt.last + 1 : bt.last;
		if (n > 0) {
			fprintf(f, "Start-up, half-second by half-second from the emulator's start (Mac OS starts):\n"
					"   time  idle  68k  PowerPC  routines  JIT (%%)   disk read KB  blocks compiled   hottest 68k code, hottest PowerPC code (256-byte blocks)\n");
			for (int b = 0; b < n; b++) {
				uint32 all = 0;
				for (int k = 0; k < P_N; k++)
					all += bt.cat[b][k];
				if (!all)
					continue;
				fprintf(f, "  %5.1f  %4.0f %4.0f %8.0f %9.0f %4.0f   %12u %16u  ", b * 0.5,
						100.0 * bt.cat[b][P_IDLE] / all, 100.0 * bt.cat[b][P_68K] / all, 100.0 * bt.cat[b][P_PPC] / all,
						100.0 * bt.cat[b][P_HOST] / all, 100.0 * bt.cat[b][P_JIT] / all,
						bt.disk_kb[b + 1] - bt.disk_kb[b], bt.blocks[b + 1] - bt.blocks[b]);
				for (int k = 0; k < 2; k++) {
					const uint32 a = bt.top[b][2 * k];
					if (!bt.top[b][2 * k + 1]) {
						fprintf(f, k ? "  -" : " -");
						continue;
					}
					char nm[48] = "";
					if (k)
						prof_find_name(a, nm);
					else
						prof_find_name68(a, nm);
					if ((a - ROMBase) < ROM_AREA_SIZE)
						fprintf(f, "%sROM+%06x%s%s", k ? ",  " : " ", a - ROMBase, nm[0] ? " " : "", nm);
					else
						fprintf(f, "%s%08x%s%s", k ? ",  " : " ", a, nm[0] ? " " : "", nm);
				}
				fprintf(f, "\n");
			}
		}
	}
	if (prof_boot_end >= 0)
		fprintf(f, "Boot ended at about %.0f s (first mostly idle 5 s).\n", prof_boot_end);
	else
		fprintf(f, "Boot end not found (never mostly idle for 5 s).\n");
	// 0.1.22: why it ended; a file still saying "not yet" was left by a
	// crash or a force quit (it is rewritten every 2 minutes while running)
	if (prof_quit) {
		fprintf(f, "Session end: at %.0f s: %s\n", prof_secs,
				QuitReasonText()[0] ? QuitReasonText() : "no reason recorded");
		if (!strncmp(QuitReasonText(), "the emulator's main loop", 24)) {	// (0.1.37)
			fprintf(f, "      last ShapeShiftShaver return instruction: pc %08x at %.1f s, %u loop(s) open then;\n"
					   "      loops open at the end: %d\n", xret_last_pc, xret_last_t, xret_last_depth, exec_depth);
			if (xret_last_depth)		// 0.1.41: the loop it ended
				fprintf(f, "      it ended the loop started at %.1f s for %s %08x\n", xret_last_enter_t,
						xret_last_enter_kind == 'I' ? "an interrupt, kernel entry" : xret_last_enter_kind == '6' ? "the 68k routine at" :
						xret_last_enter_kind == 'M' ? "the Mac OS routine at" : "the PowerPC routine at", xret_last_enter_entry);
			prof_loop_report(f);
		}
	} else
		fprintf(f, "Session end: not yet (written while running; left like this, the program stopped\n"
				   "    without quitting: a crash or a force quit)\n");
	prof_mac_stop_report(f);
	prof_freeze_report(f);
	prof_hang_report(f);
	prof_crash_report(f);
	prof_media_events(f);
	prof_net_events(f);
	prof_counts(prof_counts1);
	if (prof_boot_end >= 0) {
		prof_report(f, "AFTER BOOT (your work)", prof_work);
		const double secs = prof_secs - prof_boot_end;
		if (secs > 0) {
			const uint32 ni = prof_counts1[PC_INVAL] - prof_counts0[PC_INVAL];
			fprintf(f, "  per second: %.0f blocks compiled, %.0f code invalidations (%.0f bytes each on average),\n"
					   "              %.2f whole-cache drops (cache full), %.1f screen updates\n",
					(prof_counts1[PC_BLOCKS] - prof_counts0[PC_BLOCKS]) / secs, ni / secs,
					ni ? (double)(prof_counts1[PC_BYTES] - prof_counts0[PC_BYTES]) / ni : 0.0,
					(prof_counts1[PC_FULL] - prof_counts0[PC_FULL]) / secs,
					(prof_counts1[PC_FRAMES] - prof_counts0[PC_FRAMES]) / secs);
			// Idle: Mac OS's SynchIdleTime calls, how many slept (emul_op.cpp)
			const uint32 calls = prof_counts1[PC_IDLE_CALLS] - prof_counts0[PC_IDLE_CALLS];
			const uint32 ends = prof_counts1[PC_IDLE_ENDS] - prof_counts0[PC_IDLE_ENDS];
			const uint32 naps = prof_counts1[PC_IDLE_NAPS] - prof_counts0[PC_IDLE_NAPS];
			fprintf(f, "  idle calls (SynchIdleTime): %.0f per second, %.0f %% slept, %.0f %% napped (%s), end marks %s,\n"
					   "              %u waits for a queued event skipped (event not taken)\n",
					calls / secs, calls ? 100.0 * (prof_counts1[PC_IDLE_SLEEPS] - prof_counts0[PC_IDLE_SLEEPS]) / calls : 0.0,
					calls ? 100.0 * naps / calls : 0.0, PrefsFindBool("idlenaps") ? "naps on" : "naps off: setting idlenaps",
					ends ? "yes" : "no", prof_counts1[PC_IDLE_STALE] - prof_counts0[PC_IDLE_STALE]);
			const uint32 gaps = prof_counts1[PC_GAPS] - prof_counts0[PC_GAPS];
			fprintf(f, "  work between idle calls longer than 2 ms (each one restarts the wait before sleeping:\n"
					   "              %s): %.0f per second, %.1f ms each on average\n",
					PrefsFindBool("idlenaps") ? "2 ms awake, then naps, sleep after 50 ms" : "50 ms awake, then sleep",
					gaps / secs, gaps ? (double)(uint32)(prof_counts1[PC_GAPMS] - prof_counts0[PC_GAPMS]) / gaps : 0.0);
			// Host side (0.1.14): a slow emulator is either not given a whole
			// core (other threads, waits) or given a slow one (clock, heat)
			const double emu = (uint32)(prof_counts1[PC_CPU_EMU] - prof_counts0[PC_CPU_EMU]) / 10.0 / secs;
			const double all = (uint32)(prof_counts1[PC_CPU_ALL] - prof_counts0[PC_CPU_ALL]) / 10.0 / secs;
			const double draw = (uint32)(prof_counts1[PC_DRAW] - prof_counts0[PC_DRAW]);
			const double frames = (uint32)(prof_counts1[PC_FRAMES] - prof_counts0[PC_FRAMES]);
			fprintf(f, "  processor: emulator thread %.0f %% of a core, whole program %.0f %% (all its threads);\n"
					   "              drawing the screen (on the emulator thread) %.1f ms per update, %.1f %% of its time\n",
					emu, all, frames ? draw / frames : 0.0, 100.0 * draw / 1000.0 / secs);
			{
				const uint32 cn = prof_counts1[PC_CLK_N] - prof_counts0[PC_CLK_N];
				fprintf(f, "  emulator's core speed, measured (about MHz): %.0f on average",
						cn ? (double)(uint32)(prof_counts1[PC_CLK_SUM] - prof_counts0[PC_CLK_SUM]) / cn : 0.0);
#if defined(__linux__)
				fprintf(f, "; it moved to another core %.1f times per second, waited %.0f times per second",
						(uint32)(prof_counts1[PC_MIGR] - prof_counts0[PC_MIGR]) / secs,
						(uint32)(prof_counts1[PC_CSW] - prof_counts0[PC_CSW]) / secs);
#endif
				fprintf(f, "\n");
			}
			// slices where Mac OS was busy (idle < 10 %): thread share, clock, heat
			double n = 0, se = 0, sm = 0, st = 0, nm = 0, nt = 0, lo = 1e9, hi = 0, ck = 0, ckn = 0;
			for (size_t i = 0; i < prof_slices->size(); i++) {
				const std::vector<uint32> &c = (*prof_slices)[i];
				const uint32 *next = i + 1 < prof_slices->size() ? &(*prof_slices)[i + 1][P_N] : prof_counts1;
				const double all_s = (double)(c[P_IDLE] + c[P_HOST] + c[P_68K] + c[P_PPC] + c[P_JIT]);
				if (i * 10 < prof_boot_end || all_s <= 0 || c[P_IDLE] > 0.10 * all_s)
					continue;
				n++;
				se += (uint32)(next[PC_CPU_EMU] - c[P_N + PC_CPU_EMU]) / 100.0;	// % of 10 s
				ck += (uint32)(next[PC_CLK_SUM] - c[P_N + PC_CLK_SUM]);
				ckn += (uint32)(next[PC_CLK_N] - c[P_N + PC_CLK_N]);
				if (c[P_N + PC_MHZ]) {
					nm++; sm += c[P_N + PC_MHZ];
					const double m = c[P_N + PC_MHZ];
					lo = m < lo ? m : lo;
					hi = m > hi ? m : hi;
				}
				if (c[P_N + PC_TEMP]) { nt++; st += c[P_N + PC_TEMP]; }
			}
			if (n > 0) {
				fprintf(f, "  while Mac OS was busy (%.0f s): emulator thread %.0f %% of a core", 10 * n, se / n);
				if (ckn > 0)
					fprintf(f, ", its core measured at about %.0f MHz", ck / ckn);
				if (nm > 0)
					fprintf(f, ", fastest core %.0f MHz (%.0f-%.0f)", sm / nm, lo, hi);
				if (nt > 0)
					fprintf(f, ", hottest sensor %.0f C", st / nt);
				fprintf(f, "\n");
#if defined(__linux__)
				// r78: a governor that keeps the busy core slow (Alex's Mac Pro:
				// 3,200 MHz until 20 Dec, 1,400 since, unseen for two days)
				char gov[32] = "";
				long top = 0;
				const std::string hc = prof_host_cpu();
				const size_t at = hc.rfind(", ");
				if (ckn > 0 && at != std::string::npos && sscanf(hc.c_str(), "governor %31[^,]", gov) == 1
					&& sscanf(hc.c_str() + at + 2, "%ld MHz max", &top) == 1 && strcmp(gov, "performance") && ck / ckn < 0.6 * top)
					fprintf(f, "  SLOW PROCESSOR: with the governor \"%s\" the busy core runs at %.0f %% of its %ld MHz\n"
							   "              (full speed: README, Linux, \"Full speed\")\n", gov, 100.0 * ck / ckn / top, top);
#endif
			}
		}
	}
	prof_report(f, "WHOLE RUN (boot included)", prof_all);
	if (prof_jit && prof_secs > 0) {
		// Compiled code goes from block to block by itself (direct chaining,
		// and op_jump_next for computed branches such as the 68k emulator's
		// dispatch): it comes back to execute() only for code still cold,
		// pending interrupts, or a block-cache line held by another block.
		// Summed per 10 s slice: the 32-bit counter may wrap in a long run.
		double trips = 0;
		for (size_t i = 0; i < prof_slices->size(); i++) {
			const uint32 *next = i + 1 < prof_slices->size() ? &(*prof_slices)[i + 1][P_N] : prof_counts1;
			trips += (uint32)(next[PC_DISPATCH] - (*prof_slices)[i][P_N + PC_DISPATCH]);
		}
		fprintf(f, "  JIT loop trips (compiled code back to its C++ loop): %.0f per second\n", trips / prof_secs);
	}
	// Data moved by the disk driver (.dsk files, drives) and the host folder,
	// in total and in the busiest 10 s: a copy's speed, host side included
	for (int k = 0; k < 2; k++) {
		const int r = k ? PC_EXTFS_R : PC_DISK_R, w = k ? PC_EXTFS_W : PC_DISK_W;
		double tr = 0, tw = 0, mr = 0, mw = 0;
		for (size_t i = 0; i < prof_slices->size(); i++) {
			const uint32 *next = i + 1 < prof_slices->size() ? &(*prof_slices)[i + 1][P_N] : prof_counts1;
			const double dr = (uint32)(next[r] - (*prof_slices)[i][P_N + r]) / 1024.0;
			const double dw = (uint32)(next[w] - (*prof_slices)[i][P_N + w]) / 1024.0;
			tr += dr; tw += dw;
			if (dr / 10 > mr) mr = dr / 10;
			if (dw / 10 > mw) mw = dw / 10;
		}
		fprintf(f, "  %s: %.0f MB read, %.0f MB written; busiest 10 s: %.1f MB/s read, %.1f MB/s written;\n"
				   "      fastest second: %.1f MB/s read, %.1f MB/s written\n",
				k ? "host folder (extfs)" : "disks (.dsk, drives)", tr, tw, mr, mw,
				prof_io_max[2 * k] / 1048576.0, prof_io_max[2 * k + 1] / 1048576.0);
	}
	// The USB disk's share (0.1.65): the host's time for its requests. Little
	// time = the disk was not what Mac OS waited for
	if (usb_io_n[0] + usb_io_n[1])
		fprintf(f, "  USB disk (in the disks above): %llu reads, %.1f MB, %.1f s in the host, longest %.0f ms;\n"
				   "      %llu writes, %.1f MB, %.1f s, longest %.0f ms\n",
				(unsigned long long)usb_io_n[0], usb_io_bytes[0] / 1048576.0, usb_io_us[0] / 1e6,
				usb_io_max_us[0] / 1e3, (unsigned long long)usb_io_n[1], usb_io_bytes[1] / 1048576.0,
				usb_io_us[1] / 1e6, usb_io_max_us[1] / 1e3);
	// Network (AppleShare, printing, web): data and packets each way, and the
	// busiest 10 s. Small packets at a high rate = many round trips (latency)
	{
		double kin = 0, kout = 0, pin = 0, pout = 0, best = 0, best_in = 0, best_out = 0, best_pin = 0, best_pout = 0;
		for (size_t i = 0; i < prof_slices->size(); i++) {
			const uint32 *next = i + 1 < prof_slices->size() ? &(*prof_slices)[i + 1][P_N] : prof_counts1;
			const double di = (uint32)(next[PC_NET_IN] - (*prof_slices)[i][P_N + PC_NET_IN]);
			const double dout = (uint32)(next[PC_NET_OUT] - (*prof_slices)[i][P_N + PC_NET_OUT]);
			const double dpi = (uint32)(next[PC_NETP_IN] - (*prof_slices)[i][P_N + PC_NETP_IN]);
			const double dpo = (uint32)(next[PC_NETP_OUT] - (*prof_slices)[i][P_N + PC_NETP_OUT]);
			kin += di; kout += dout; pin += dpi; pout += dpo;
			if (di + dout > best) {
				best = di + dout; best_in = di; best_out = dout; best_pin = dpi; best_pout = dpo;
			}
		}
		fprintf(f, "  network: %.1f MB in, %.1f MB out, %.0f packets in, %.0f out;\n"
				   "      busiest 10 s: %.0f KB/s in, %.0f KB/s out, %.0f packets/s in, %.0f out\n",
				kin / 1024, kout / 1024, pin, pout, best_in / 10, best_out / 10, best_pin / 10, best_pout / 10);
		// Network timing over the whole run (0.1.16): first slice -> end
		if (!prof_slices->empty()) {
			const uint32 *c0 = &(*prof_slices)[0][P_N];
			const uint32 ln = prof_counts1[PC_LAT_N] - c0[PC_LAT_N], an = prof_counts1[PC_ANS_N] - c0[PC_ANS_N],
						 nn = prof_counts1[PC_NET_N] - c0[PC_NET_N];
			if (ln || an || nn)
				fprintf(f, "  network timing: Mac OS took arriving packets after %.2f ms on average, answered\n"
						   "      %.2f ms after taking them; the network answered %.2f ms after Mac OS sent\n",
						ln ? (uint32)(prof_counts1[PC_LAT_T] - c0[PC_LAT_T]) / 100.0 / ln : 0.0,
						an ? (uint32)(prof_counts1[PC_ANS_T] - c0[PC_ANS_T]) / 100.0 / an : 0.0,
						nn ? (uint32)(prof_counts1[PC_NET_T] - c0[PC_NET_T]) / 100.0 / nn : 0.0);
			if (ether_irq_n)
				fprintf(f, "      (taking: %.2f ms on average until Mac OS's network interrupt ran, the rest\n"
						   "      Open Transport taking the packets)\n", ether_irq_us / 1000.0 / ether_irq_n);
			// TCP shape (0.1.21): ping-pong of bursts (index 0 from the network, 1 from Mac OS)
			if (ether_tcp_bursts[0] && ether_tcp_bursts[1]) {
				fprintf(f, "  TCP data: from the network %.1f MB in %u bursts of %.1f KB on average (largest %.0f KB),\n"
						   "      from Mac OS %.1f MB in %u bursts of %.1f KB (largest %.0f KB)\n",
						ether_tcp_bytes[0] / 1e6, ether_tcp_bursts[0], ether_tcp_burst_bytes[0] / 1024.0 / ether_tcp_bursts[0], ether_tcp_burst_max[0] / 1024.0,
						ether_tcp_bytes[1] / 1e6, ether_tcp_bursts[1], ether_tcp_burst_bytes[1] / 1024.0 / ether_tcp_bursts[1], ether_tcp_burst_max[1] / 1024.0);
				fprintf(f, "      turns: the network began its burst %.2f ms after Mac OS's last data, Mac OS %.2f ms\n"
						   "      after the network's; windows offered: Mac OS %.1f KB, slirp %.1f KB on average\n",
						ether_tcp_turns[0] ? ether_tcp_turn_us[0] / 1000.0 / ether_tcp_turns[0] : 0.0,
						ether_tcp_turns[1] ? ether_tcp_turn_us[1] / 1000.0 / ether_tcp_turns[1] : 0.0,
						ether_tcp_win_n[1] ? ether_tcp_win[1] / 1024.0 / ether_tcp_win_n[1] : 0.0,
						ether_tcp_win_n[0] ? ether_tcp_win[0] / 1024.0 / ether_tcp_win_n[0] : 0.0);
				extern uint64 ether_tcp_turn_slept_us, ether_tcp_turn_napped_us;	// ether.cpp (r75)
				if (ether_tcp_turns[1])
					fprintf(f, "      of Mac OS's %.2f ms: %.2f asleep (idle wait), %.2f napping, the rest working\n",
							ether_tcp_turn_us[1] / 1000.0 / ether_tcp_turns[1],
							ether_tcp_turn_slept_us / 1000.0 / ether_tcp_turns[1],
							ether_tcp_turn_napped_us / 1000.0 / ether_tcp_turns[1]);
				extern uint32 netwake_stretches;	// ether.cpp (r88)
				if (netwake_stretches)
					fprintf(f, "      WaitNextEvent's sleep cut to one tick during %u stretches of data (setting netwake)\n", netwake_stretches);
			}
		}
		if (ether_sl_ping[0] || ether_sl_ping[3])		// 0.1.38: real pings through ICMP sockets
			fprintf(f, "  pings from Mac OS: %u sent through an ICMP socket (%s), %u answered, %u unanswered;\n"
					   "      %u imitated the old way (UDP to port 7: no ICMP socket allowed on this computer)\n",
					ether_sl_ping[0], ether_sl_ping[4] == 1 ? "datagram" : ether_sl_ping[4] == 2 ? "raw or BSD" : "none",
					ether_sl_ping[1], ether_sl_ping[2], ether_sl_ping[3]);
		if (ether_sl_tcp[0] || ether_sl_tcp[1] || ether_sl_tcp[2] || ether_sl_tcp[3])	// 0.1.39
			fprintf(f, "  slirp's TCP toward Mac OS: %u retransmit timeouts (%u packets sent again),\n"
					   "      %u duplicate packets from Mac OS, %u connections given up (no answer)\n",
					ether_sl_tcp[0], ether_sl_tcp[1], ether_sl_tcp[2], ether_sl_tcp[3]);
		if (ether_ring_drops || ether_ring_waits)		// 0.1.17 queues (whole session)
			fprintf(f, "  network queues: %u packets dropped (queue full), slirp held packets %u times\n"
					   "      (Mac OS had not taken the earlier ones yet)\n",
					ether_ring_drops, ether_ring_waits);
	}
	if (!prof_slices->empty())
		prof_slice_close(prof_slices->size() - 1, false);
	fprintf(f, "\nTimeline, 10 s per line: idle / 68k / PowerPC / routines / JIT (%%),\n"
			   "  then per second: screen updates, blocks compiled, invalidations, whole-cache drops,\n"
			   "  disk MB read, disk MB written, idle calls, idle calls that slept (0.1.57: or napped),\n"
			   "  network KB in, KB out,\n"
			   "  network packets in, out (0.1.22: a connection being tried shows here, not in KB),\n"
			   "  processor %% used by the program and by its emulator thread, drawing ms per second,\n"
			   "  fastest core MHz and hottest sensor C at the start of those 10 s (Linux; 0 = unknown),\n"
			   "  emulator's core speed measured (about MHz), work gaps between idle calls per second,\n"
			   "  moves of the emulator thread to another core per second (Linux),\n"
			   "%s"
			   "  then the hottest 68k and PowerPC code of those 10 s (256-byte block, %% of that kind)\n",
			prof_counts1[PC_RAVE] ? "  pictures per second of our 3D engine (3D...; r81), how bright on average (of 255; r84),\n" : "");
	for (size_t i = 0; i < prof_slices->size(); i++) {
		const std::vector<uint32> &c = (*prof_slices)[i];
		const double n = (double)(c[P_IDLE] + c[P_HOST] + c[P_68K] + c[P_PPC] + c[P_JIT]);
		const uint32 *next = i + 1 < prof_slices->size() ? &(*prof_slices)[i + 1][P_N] : prof_counts1;
		if (n > 0)
			fprintf(f, "  %4u s  %3.0f %3.0f %3.0f %3.0f %3.0f   %5.1f %7.0f %5.0f %5.1f %6.1f %6.1f %6.0f %5.0f %6.0f %6.0f", (unsigned)(i * 10),
					100 * c[P_IDLE] / n, 100 * c[P_68K] / n, 100 * c[P_PPC] / n, 100 * c[P_HOST] / n,
					100 * c[P_JIT] / n, (next[PC_FRAMES] - c[P_N + PC_FRAMES]) / 10.0,
					(next[PC_BLOCKS] - c[P_N + PC_BLOCKS]) / 10.0, (next[PC_INVAL] - c[P_N + PC_INVAL]) / 10.0,
					(next[PC_FULL] - c[P_N + PC_FULL]) / 10.0,
					(uint32)(next[PC_DISK_R] - c[P_N + PC_DISK_R]) / 10240.0,
					(uint32)(next[PC_DISK_W] - c[P_N + PC_DISK_W]) / 10240.0,
					(uint32)(next[PC_IDLE_CALLS] - c[P_N + PC_IDLE_CALLS]) / 10.0,
					(uint32)(next[PC_IDLE_SLEEPS] + next[PC_IDLE_NAPS] - c[P_N + PC_IDLE_SLEEPS] - c[P_N + PC_IDLE_NAPS]) / 10.0,
					(uint32)(next[PC_NET_IN] - c[P_N + PC_NET_IN]) / 10.0,
					(uint32)(next[PC_NET_OUT] - c[P_N + PC_NET_OUT]) / 10.0);
		else
			continue;
		fprintf(f, " %5.1f %5.1f", (uint32)(next[PC_NETP_IN] - c[P_N + PC_NETP_IN]) / 10.0,
				(uint32)(next[PC_NETP_OUT] - c[P_N + PC_NETP_OUT]) / 10.0);
		fprintf(f, "  %4.0f %4.0f %5.0f %5u %3u",
				(uint32)(next[PC_CPU_ALL] - c[P_N + PC_CPU_ALL]) / 100.0,
				(uint32)(next[PC_CPU_EMU] - c[P_N + PC_CPU_EMU]) / 100.0,
				(uint32)(next[PC_DRAW] - c[P_N + PC_DRAW]) / 10.0, c[P_N + PC_MHZ], c[P_N + PC_TEMP]);
		{
			const uint32 cn = next[PC_CLK_N] - c[P_N + PC_CLK_N];
			fprintf(f, " %5u %5.0f %5.1f", cn ? (uint32)(next[PC_CLK_SUM] - c[P_N + PC_CLK_SUM]) / cn : 0,
					(uint32)(next[PC_GAPS] - c[P_N + PC_GAPS]) / 10.0, (uint32)(next[PC_MIGR] - c[P_N + PC_MIGR]) / 10.0);
			if (prof_counts1[PC_RAVE])			// a game's speed, scene by scene
				fprintf(f, "  3D %5.1f of %3u", (uint32)(next[PC_RAVE] - c[P_N + PC_RAVE]) / 10.0,
						next[PC_RAVE] == c[P_N + PC_RAVE] ? 0 : (uint32)(next[PC_LEVELS] - c[P_N + PC_LEVELS]) / (uint32)(next[PC_RAVE] - c[P_N + PC_RAVE]));
		}
		const uint32 *top = 4 * i + 3 < prof_slice_top->size() ? &(*prof_slice_top)[4 * i] : NULL;
		for (int k = 0; top && k < 2; k++) {
			const uint32 a = top[2 * k], hits = top[2 * k + 1], all = c[k ? P_PPC : P_68K];
			if (!hits || !all)
				fprintf(f, "   %s -", k ? "ppc" : "68k");
			else if (a - ROMBase < ROM_AREA_SIZE)
				fprintf(f, "   %s ROM+%06x %3.0f", k ? "ppc" : "68k", a - ROMBase, 100.0 * hits / all);
			else
				fprintf(f, "   %s %08x   %3.0f", k ? "ppc" : "68k", a, 100.0 * hits / all);
		}
		fprintf(f, "\n");
	}
	fclose(f);
	printf("Profile written to %s\n", path.c_str());
}


/*
 *  Initialize CPU emulation
 */

void init_emul_ppc(void)
{
	// Get pointer to KernelData in host address space
	kernel_data = (KernelData *)Mac2HostAddr(KERNEL_DATA_BASE);

	// Initialize main CPU emulator. Other threads (clock tick, network,
	// sound) call TriggerInterrupt() at any time: the pointer is published
	// only once the object is complete (release; 0.1.51, thread checker)
	sheepshaver_cpu *new_cpu = new sheepshaver_cpu();
	__atomic_store_n(&ppc_cpu, new_cpu, __ATOMIC_RELEASE);
	sigsegv_set_dump_state(sigsegv_fatal);
	ppc_cpu->set_register(powerpc_registers::GPR(3), any_register((uint32)ROMBase + 0x30d000));
	ppc_cpu->set_register(powerpc_registers::GPR(4), any_register(KernelDataAddr + 0x1000));
	WriteMacInt32(XLM_RUN_MODE, MODE_68K);
	ppc_illegal_hook = prof_illegal_hook;		// crash places and notice (0.1.22)
	ppc_crash_stop_hook = crash_stop_hook;		// r69
	// Where code may run (0.1.24): a jump elsewhere is checked before its
	// first fetch (stray_jump_hook); kernel data and low memory included
	static const uint32 lists[][2] = {
		{0, 0x3000}, {KERNEL_DATA_BASE, 0x2000}, {KERNEL_DATA2_BASE, 0x2000} };
	int n = 0;
	ppc_code_base[n] = RAMBase; ppc_code_size[n++] = RAMSize;
	ppc_code_base[n] = ROMBase; ppc_code_size[n++] = ROM_AREA_SIZE;
	ppc_code_base[n] = SheepMem::MacBase(); ppc_code_size[n++] = SheepMem::MacSize();
	for (int i = 0; i < 3; i++) {
		ppc_code_base[n] = lists[i][0]; ppc_code_size[n++] = lists[i][1];
	}
	if (DREmulatorReady) {
#if defined(__APPLE__) && defined(__x86_64__) || defined(SSS_NOZERO)
		// The DR's own code reaches its control words (kernel data) without
		// faults: its lmw/stmw/lwarx/stwcx./dcbz on the exact handlers (0.1.38)
		ppc_jit_exact_mem_lo = DR_EMULATOR_BASE;
		ppc_jit_exact_mem_hi = DR_EMULATOR_BASE + DR_EMULATOR_SIZE;
#endif
		ppc_code_base[n] = DR_EMULATOR_BASE; ppc_code_size[n++] = DR_EMULATOR_SIZE;
		ppc_code_base[n] = DR_CACHE_BASE; ppc_code_size[n++] = DR_CACHE_SIZE;
	}
	ppc_new_block_hook = stray_jump_hook;
	ppc_code_ranges = n;						// last: the check starts here
	prof_start();

#if ENABLE_MON
	// Install "regs" command in cxmon
	mon_add_command("regs", dump_registers, "regs                     Dump PowerPC registers\n");
	mon_add_command("log", dump_log, "log                      Dump PowerPC emulation log\n");
#endif

#if EMUL_TIME_STATS
	emul_start_time = clock();
#endif
}

/*
 *  Deinitialize emulation
 */

void exit_emul_ppc(void)
{
	prof_stop();						// before the CPU goes away
	hw_fermer();						// 'SSSh': what is still under way is dropped, without waiting for the network
#if EMUL_TIME_STATS
	clock_t emul_end_time = clock();

	printf("### Statistics for SheepShaver emulation parts\n");
	const clock_t emul_time = emul_end_time - emul_start_time;
	printf("Total emulation time : %.1f sec\n", double(emul_time) / double(CLOCKS_PER_SEC));
	printf("Total interrupt count: %d (%2.1f Hz)\n", interrupt_count,
		   (double(interrupt_count) * CLOCKS_PER_SEC) / double(emul_time));
	printf("Total ppc interrupt count: %d (%2.1f %%)\n", ppc_interrupt_count,
		   (double(ppc_interrupt_count) * 100.0) / double(interrupt_count));

#define PRINT_STATS(LABEL, VAR_PREFIX) do {								\
		printf("Total " LABEL " count : %d\n", VAR_PREFIX##_count);		\
		printf("Total " LABEL " time  : %.1f sec (%.1f%%)\n",			\
			   double(VAR_PREFIX##_time) / double(CLOCKS_PER_SEC),		\
			   100.0 * double(VAR_PREFIX##_time) / double(emul_time));	\
	} while (0)

	PRINT_STATS("Execute68k[Trap] execution", exec68k);
	PRINT_STATS("NativeOp execution", native_exec);
	PRINT_STATS("MacOS routine execution", macos_exec);

#undef PRINT_STATS
	printf("\n");
#endif

	// Out of sight of the other threads first, then deleted (0.1.51)
	sheepshaver_cpu *old_cpu = ppc_cpu;
	__atomic_store_n(&ppc_cpu, (sheepshaver_cpu *)NULL, __ATOMIC_RELEASE);
	delete old_cpu;
}

#if PPC_ENABLE_JIT && PPC_REENTRANT_JIT
// Initialize EmulOp trampolines
void init_emul_op_trampolines(basic_dyngen & dg)
{
	typedef void (JIT_ABI *func_t)(dyngen_cpu_base, uint32);
	func_t func;

	// EmulOp
	emul_op_trampoline = dg.gen_start();
	func = &sheepshaver_cpu::call_execute_emul_op;
	dg.gen_invoke_CPU_T0(func);
	dg.gen_exec_return();
	dg.gen_end();

	// NativeOp
	native_op_trampoline = dg.gen_start();
	func = &sheepshaver_cpu::call_execute_native_op;
	dg.gen_invoke_CPU_T0(func);	
	dg.gen_exec_return();
	dg.gen_end();

	D(bug("EmulOp trampoline:   %p\n", emul_op_trampoline));
	D(bug("NativeOp trampoline: %p\n", native_op_trampoline));
}
#endif

/*
 *  Emulation loop
 */

void emul_ppc(uint32 entry)
{
#if 0
	ppc_cpu->start_log();
#endif
	// start emulation loop and enable code translation or caching
	ppc_cpu->execute(entry);
	loop_note('T', ppc_cpu->prof_pc(), 0, ppc_cpu->prof_gpr(1));	// should never get here (0.1.41)
}

/*
 *  Handle PowerPC interrupt
 */

void TriggerInterrupt(void)
{
	idle_resume();
#if 0
  WriteMacInt32(0x16a, ReadMacInt32(0x16a) + 1);
#else
  // Trigger interrupt to main cpu only (any thread: acquire pairs with
  // the release in init_emul_ppc, 0.1.51)
  if (sheepshaver_cpu *cpu = __atomic_load_n(&ppc_cpu, __ATOMIC_ACQUIRE))
	  cpu->trigger_interrupt();
#if SSS_COMMON_ENGINE
  if (engine_on)
	  ce_irq();
#endif
#endif
}

// Mac OS stopped answering (0.1.32): no clock tick has reached it for 10 s
// while its thread keeps running (HandleInterrupt runs then all the same: the
// tick thread wakes it each tick; inside an interrupt that never ends it is
// HandleInterruptNested, r69). Its mouse, keyboard and screen are dead:
// Mac OS or a program waits in a loop with its interrupts off. M4, 8 Dec:
// after a game crashed, code it had left behind waited for a disk read that
// could not finish; a force quit was the only way out, disks not closed.
// Now ShapeShiftShaver asks by itself. Only after Mac OS's first idle call
// (its boot keeps interrupts off for long stretches), not while the macOS
// Settings window pauses it.
static void freeze_check(void)
{
	static uint32 served_seen, calls;
	static uint64 since_us, asked_us;
	const uint32 served = TickStats[3];
	if (served != served_seen || !idle_calls || prof_settings_open) {
		served_seen = served;
		calls = 0;
		since_us = asked_us = 0;
		return;
	}
	const uint64 now = GetTicks_usec();
	if (!since_us)
		since_us = now;
	if (++calls < 300 || now - since_us < 10000000)	// 10 s, 5 s of it with this thread running
		return;
	if (asked_us && now - asked_us < 60000000)		// "Wait": asked again a minute later
		return;
	const uint32 secs = (uint32)((now - since_us) / 1000000);
	char msg[900];
	snprintf(msg, sizeof(msg), "Mac OS has stopped answering: no clock tick has reached it for %u s, "
			 "although it keeps running. A program, or Mac OS, waits in a loop with its interrupts off, "
			 "so the mouse, the keyboard and the screen cannot reach it (a real Mac freezes the same way).\n\n"
			 "Quit: ShapeShiftShaver quits now. Changes not saved in Mac OS programs are lost, Mac OS "
			 "checks the disk at the next start, the profile is written.\n"
			 "Restart Mac OS: the same, then a fresh start.\n"
			 "Wait: Mac OS goes on; you are asked again a minute later.", secs);
	fprintf(stderr, "%s\n", msg);
	if (!freeze_asked++)
		freeze_asked_t = prof_t_now;
	int choice = 0;
#ifdef USE_SDL_VIDEO
	if (!getenv("SSS_NO_ALERTS"))
		choice = VideoAskChoice3(msg, "Wait", "Quit", "Restart Mac OS");
#endif
	freeze_answer = choice == 1 || choice == 2 ? choice : 0;
	asked_us = GetTicks_usec();
	if (freeze_answer) {
		char why[160];
		snprintf(why, sizeof(why), "Mac OS stopped answering (no clock tick for %u s): %s chosen", secs,
				 freeze_answer == 2 ? "Restart Mac OS" : "Quit");
		SetQuitReason(why);
		if (freeze_answer == 2)
			RelaunchRequested = true;			// a fresh ShapeShiftShaver, as after Restart (0.1.20)
		QuitEmulator();
	}
}

// 0.1.41: FR and FI (FPSCR) of the last floating-point operation are
// worked out lazily, when FPSCR is next read (A5, 1 Dec). The CPU loop
// copies the registers before calling HandleInterrupt and copies them back
// after (ppc-cpu.cpp check_spcflags). interrupt() worked FR/FI out into the
// LIVE FPSCR and forgot the operation; the copy, taken before, lacked them,
// and went back: FR/FI lost whenever a clock tick came between the
// operation and the next read of FPSCR (probe, values always right: Mac Pro
// 0.1.13 case 6167, 0.1.23 case 18163, M4 0.1.40 case 7585). Now they go
// into the copy first; whatever interrupt code leaves recorded belongs to
// it and is dropped when the copy goes back.
static void handle_interrupt(powerpc_registers *r);
void ppc_fp_forget_last_op(void);		// ppc-execute.cpp
void HandleInterrupt(powerpc_registers *r)
{
	ppc_fp_host_env_check();			// host code may have run (the settling computes)
	ppc_fp_settle_fpscr(r->fpscr);
	handle_interrupt(r);
	ppc_fp_forget_last_op();
}

// A clock tick that arrives while an interrupt is still being handled (the
// kernel or a 68k handler runs inside HandleInterrupt): Mac OS gets nothing,
// as before, but the host side must stay alive. M4, 19 Dec (r68): a program
// crashed at Shut Down and Mac OS died inside an interrupt handed to its
// kernel; from then on no tick reached the lines below: macOS's events were
// not taken (its beach ball) and the "Mac OS has stopped answering" question
// never came; Force Quit was the only way out, disks not closed. Same
// floating-point care as HandleInterrupt: host code runs here.
void HandleInterruptNested(powerpc_registers *r)
{
	ppc_fp_host_env_check();
	ppc_fp_settle_fpscr(r->fpscr);
#ifdef USE_SDL_VIDEO
	SDL_PumpEvents();
	ppc_fp_host_env_check();
	if (video_grab_ask)					// the mouse given back even when Mac OS is dead (r80)
		VideoGrabAsked();
	if (video_quit_ask)					// window closed while Mac OS did not answer
		VideoQuitAsk();
#endif
	freeze_check();
	ppc_fp_forget_last_op();
}

static void handle_interrupt(powerpc_registers *r)
{
#ifdef USE_SDL_VIDEO
	// We must fill in the events queue in the same thread that did call SDL_SetVideoMode()
	SDL_PumpEvents();
	ppc_fp_host_env_check();			// host code ran on the emulator's thread
	if (video_grab_ask)					// Ctrl+Alt+G: the mouse captured, or let go (r80)
		VideoGrabAsked();
	if (video_quit_ask)					// window closed while Mac OS did not answer:
		VideoQuitAsk();					// quit at once? (0.1.27; Ctrl+Esc is taken by some desktops)
	if (video_settings_ask) {			// hotkey + comma (r74): Mac OS waits while it is open
		video_settings_ask = false;
		VideoSettingsWindow();
	}
#endif
	freeze_check();						// no clock tick for 10 s: ask (0.1.32)
	if (crash_notice == 1)				// a program crashed: tell, once (0.1.22)
		crash_notice_show();
	if (DREmulatorReady)
		dr_refill_watch();
	if (prof_on) {						// profiles: speed of this core, every ~0.5 s
		static uint32 k;
		if (++k >= 30) {
			k = 0;
			prof_clock_sample();
		}
	}

	// Do nothing if interrupts are disabled
	if (int32(ReadMacInt32(XLM_IRQ_NEST)) > 0)
		return;
	if (exec_depth == 0 && r->gpr[1] != KernelDataAddr)
		kbook_check(r);						// kernel record vs run mode (profile; 0.1.35)

	// Update interrupt count
#if EMUL_TIME_STATS
	interrupt_count++;
#endif

	// Interrupt action depends on current run mode, checked against the
	// kernel's record first (0.1.37): the 68k emulator runs (68k mode; the
	// kernel itself never gets here) while the record says native code
	// does = the record is wrong; the emulator's next Mixed Mode call would
	// loop for ever (see kernel_native_current). Set right here. (EMUL_OP
	// mode is left to execute_68k, which keeps the record and the
	// emulator's saved state either way)
	uint32 mode = ReadMacInt32(XLM_RUN_MODE);
	if (mode == MODE_68K && kernel_native_current()) {
		recfix_note(r->pc, mode);
		kernel_record_to_system();
	}
	switch (mode) {
	case MODE_68K:
		// 68k emulator active, trigger 68k interrupt level 1
		irq_log_note(r, IRQ_68K);
		WriteMacInt16(ReadMacInt32(KERNEL_DATA_BASE + 0x67c), 1);
		r->cr.set(r->cr.get() | ReadMacInt32(KERNEL_DATA_BASE + 0x674));
		break;

#if INTERRUPTS_IN_NATIVE_MODE
	case MODE_NATIVE:
		// 68k emulator inactive, in nanokernel?
		if (r->gpr[1] != KernelDataAddr) {

			// Only from the outermost CPU loop (0.1.35, see exec_depth_leave):
			// inside a nested one (the previous interrupt still being processed,
			// a routine called by ShapeShiftShaver) the kernel could resume the
			// trampolines out of order. Waits; raised again when the loops
			// unwind (normally well under a millisecond).
			if (exec_depth != 0) {
				irq_log_note(r, IRQ_NESTED);
				irq_nested_count++;
				irq_nested_wait = true;
				break;
			}

			// Hold it while the kernel says its 68k emulator context runs
			// (flags 0x660 bit 8, GlobalFlagSystem) and that context does not
			// take this exception itself (0x664 = Enables, bit 0 clear): the
			// kernel would switch to the emulator context it thinks already
			// runs and stop Mac OS for good (SystemCrash; M4, 8 Dec). Means the
			// record no longer matches the run mode (kbook_check notes it).
			// The next tick tries again (0.1.29).
			const uint32 kflags = ReadMacInt32(KERNEL_DATA_BASE + 0x660);
			const bool taking = ReadMacInt32(KERNEL_DATA_BASE + 0x664) & 0x80000000;
			if ((kflags & 0x00800000) && !taking) {
				irq_log_note(r, IRQ_HELD);
				irq_note_held(r, kflags);
				break;
			}

			// Prepare for 68k interrupt level 1
			WriteMacInt16(ReadMacInt32(KERNEL_DATA_BASE + 0x67c), 1);
			WriteMacInt32(ReadMacInt32(KERNEL_DATA_BASE + 0x658) + 0xdc,
						  ReadMacInt32(ReadMacInt32(KERNEL_DATA_BASE + 0x658) + 0xdc)
						  | ReadMacInt32(KERNEL_DATA_BASE + 0x674));
      
			// Execute nanokernel interrupt routine (this will activate the 68k emulator)
			DisableInterrupt();
			irq_log_note(r, IRQ_NATIVE);
			if (ROMType == ROMTYPE_NEWWORLD)
				ppc_cpu->interrupt(ROMBase + 0x312b1c);
			else
				ppc_cpu->interrupt(ROMBase + 0x312a3c);
		}
		break;
#endif
    
#if INTERRUPTS_IN_EMUL_OP_MODE
	case MODE_EMUL_OP:
		// 68k emulator active, within EMUL_OP routine, execute 68k interrupt routine directly when interrupt level is 0
		irq_log_note(r, (ReadMacInt32(XLM_68K_R25) & 7) == 0 ? IRQ_EMUL_OP : IRQ_EMUL_OP_MASKED);
		if ((ReadMacInt32(XLM_68K_R25) & 7) == 0) {
#if EMUL_TIME_STATS
			const clock_t interrupt_start = clock();
#endif
#if 1
			// Execute full 68k interrupt routine
			M68kRegisters r;
			uint32 old_r25 = ReadMacInt32(XLM_68K_R25);	// Save interrupt level
			WriteMacInt32(XLM_68K_R25, 0x21);			// Execute with interrupt level 1
			static const uint8 proc_template[] = {
				0x3f, 0x3c, 0x00, 0x00,			// move.w	#$0000,-(sp)	(fake format word)
				0x48, 0x7a, 0x00, 0x0a,			// pea		@1(pc)			(return address)
				0x40, 0xe7,						// move		sr,-(sp)		(saved SR)
				0x20, 0x78, 0x00, 0x064,		// move.l	$64,a0
				0x4e, 0xd0,						// jmp		(a0)
				M68K_RTS >> 8, M68K_RTS & 0xff	// @1
			};
			BUILD_SHEEPSHAVER_PROCEDURE(proc);
			Execute68k(proc, &r);
			WriteMacInt32(XLM_68K_R25, old_r25);		// Restore interrupt level
#else
			// Only update cursor
			if (HasMacStarted()) {
				if (InterruptFlags & INTFLAG_VIA) {
					ClearInterruptFlag(INTFLAG_VIA);
					ADBInterrupt();
					ExecuteNative(NATIVE_VIDEO_VBL);
				}
			}
#endif
#if EMUL_TIME_STATS
			interrupt_time += (clock() - interrupt_start);
#endif
		}
		break;
#endif
	}
}

JIT_ABI void sheepshaver_cpu::call_execute_native_op(powerpc_cpu * cpu, uint32 selector) {
	static_cast<sheepshaver_cpu *>(cpu)->execute_native_op(selector);
}

// Execute NATIVE_OP routine
static int native_block_move(uint32 src, uint32 dst, uint32 count);	// below (0.1.46)

void sheepshaver_cpu::execute_native_op(uint32 selector)
{
#if EMUL_TIME_STATS
	native_exec_count++;
	const clock_t native_exec_start = clock();
#endif
	const int prof_saved = prof_where;		// profiler: host routine
	prof_where = PROF_HOST;
	prof_host_op = PROF_NATIVE_OP + selector;

	switch (selector) {
	case NATIVE_PATCH_NAME_REGISTRY:
		DoPatchNameRegistry();
		break;
	case NATIVE_VIDEO_INSTALL_ACCEL:
		VideoInstallAccel();
		break;
	case NATIVE_VIDEO_VBL:
		video_vbl_checked();
		break;
	case NATIVE_VIDEO_DO_DRIVER_IO:
		gpr(3) = (int32)(int16)VideoDoDriverIO(gpr(3), gpr(4), gpr(5), gpr(6), gpr(7));
		break;
	case NATIVE_ETHER_AO_GET_HWADDR:
		AO_get_ethernet_address(gpr(3));
		break;
	case NATIVE_ETHER_AO_ADD_MULTI:
		AO_enable_multicast(gpr(3));
		break;
	case NATIVE_ETHER_AO_DEL_MULTI:
		AO_disable_multicast(gpr(3));
		break;
	case NATIVE_ETHER_AO_SEND_PACKET:
		ether_count_sent(gpr(3));			// profiles: traffic out
		AO_transmit_packet(gpr(3));
		break;
	case NATIVE_ETHER_IRQ:
		EtherIRQ();
		break;
	case NATIVE_ETHER_INIT:
		gpr(3) = InitStreamModule((void *)gpr(3));
		break;
	case NATIVE_ETHER_TERM:
		TerminateStreamModule();
		break;
	case NATIVE_ETHER_OPEN:
		gpr(3) = ether_open((queue_t *)gpr(3), (void *)gpr(4), gpr(5), gpr(6), (void*)gpr(7));
		break;
	case NATIVE_ETHER_CLOSE:
		gpr(3) = ether_close((queue_t *)gpr(3), gpr(4), (void *)gpr(5));
		break;
	case NATIVE_ETHER_WPUT:
		gpr(3) = ether_wput((queue_t *)gpr(3), (mblk_t *)gpr(4));
		break;
	case NATIVE_ETHER_RSRV:
		gpr(3) = ether_rsrv((queue_t *)gpr(3));
		break;
	case NATIVE_NQD_SYNC_HOOK:
		gpr(3) = NQD_sync_hook(gpr(3));
		break;
	case NATIVE_NQD_UNKNOWN_HOOK:
		gpr(3) = NQD_unknown_hook(gpr(3));
		break;
	case NATIVE_NQD_BITBLT_HOOK:
		gpr(3) = NQD_bitblt_hook(gpr(3));
		break;
	case NATIVE_NQD_BITBLT:
		NQD_bitblt(gpr(3));
		break;
	case NATIVE_NQD_FILLRECT_HOOK:
		gpr(3) = NQD_fillrect_hook(gpr(3));
		break;
	case NATIVE_NQD_INVRECT:
		NQD_invrect(gpr(3));
		break;
	case NATIVE_NQD_FILLRECT:
		NQD_fillrect(gpr(3));
		break;
	case NATIVE_SERIAL_NOTHING:
	case NATIVE_SERIAL_OPEN:
	case NATIVE_SERIAL_PRIME_IN:
	case NATIVE_SERIAL_PRIME_OUT:
	case NATIVE_SERIAL_CONTROL:
	case NATIVE_SERIAL_STATUS:
	case NATIVE_SERIAL_CLOSE: {
		typedef int16 (*SerialCallback)(uint32, uint32);
		static const SerialCallback serial_callbacks[] = {
			SerialNothing,
			SerialOpen,
			SerialPrimeIn,
			SerialPrimeOut,
			SerialControl,
			SerialStatus,
			SerialClose
		};
		gpr(3) = serial_callbacks[selector - NATIVE_SERIAL_NOTHING](gpr(3), gpr(4));
		break;
	}
	case NATIVE_GET_RESOURCE:
		get_resource(ReadMacInt32(XLM_GET_RESOURCE));
		break;
	case NATIVE_GET_1_RESOURCE:
		get_resource(ReadMacInt32(XLM_GET_1_RESOURCE));
		break;
	case NATIVE_GET_IND_RESOURCE:
		get_resource(ReadMacInt32(XLM_GET_IND_RESOURCE));
		break;
	case NATIVE_GET_1_IND_RESOURCE:
		get_resource(ReadMacInt32(XLM_GET_1_IND_RESOURCE));
		break;
	case NATIVE_R_GET_RESOURCE:
		get_resource(ReadMacInt32(XLM_R_GET_RESOURCE));
		break;
	case NATIVE_MAKE_EXECUTABLE:
		MakeExecutable(0, gpr(4), gpr(5));
		break;
	case NATIVE_CHECK_LOAD_INVOC:
		check_load_invoc(gpr(3), gpr(4), gpr(5));
		break;
	case NATIVE_NAMED_CHECK_LOAD_INVOC:
		named_check_load_invoc(gpr(3), gpr(4), gpr(5));
		break;
	case NATIVE_KCALL_SELF: {			// Mixed Mode KCall 1 to the context the kernel says runs
		// (rom_patches.cpp stub, 0.1.37): the 68k emulator runs here, so its
		// context is the one being left. The record says so now; the stub
		// then stores r7-r13 into the emulator's block (0.1.42: nothing was
		// stored yet; 0.1.37 had put them over the native block's own)
		const uint32 kd = KERNEL_DATA_BASE;
		const uint32 cb = ReadMacInt32(kd + 0x65c), scp = ReadMacInt32(kd + 0x658);
		if (!kself_count++) {
			kself_t = prof_t_now;
			kself_r24 = gpr(24);
			kself_lr = lr();
			kself_flags = ReadMacInt32(kd + 0x660);
			kself_mode = ReadMacInt32(XLM_RUN_MODE);
		}
		if (scp && cb != scp)
			kernel_record_to_system();		// the stub reloads r6 from it
		break;
	}
	case NATIVE_EXC_ILLEGAL:			// 68k emulator, illegal or F-line instruction (0.1.32):
	case NATIVE_EXC_FLINE: {			// what the ROM's "li r6,vector" did, plus a note
		gpr(6) = selector == NATIVE_EXC_ILLEGAL ? 0x10 : 0x2c;
		uint32 g[32];
		for (int i = 0; i < 32; i++)
			g[i] = gpr(i);
		exc68_note(g);
		break;
	}
	case NATIVE_BLOCKMOVE:				// BlockMove / BlockMoveData from PowerPC code (0.1.46):
	case NATIVE_BLOCKMOVE_DATA: {		// cr0 tells the thunk: eq copied, gt nothing to copy,
		static const uint32 cr0[3] = {0x80000000, 0x20000000, 0x40000000};	// lt Mac OS's own routine
		int r = native_block_move(gpr(3), gpr(4), gpr(5));
		if (r == 2 && selector == NATIVE_BLOCKMOVE_DATA)
			r = 1;						// its thunk only asks "done?"
		cr().set((get_cr() & 0x0fffffff) | cr0[r]);
		break;
	}
	case NATIVE_COPYBITS: {				// r70: cr0.eq = done here, lt = Mac OS's own routine
		extern bool NQD_copybits_stretch(uint32, uint32, uint32, uint32, uint32, uint32);
		const bool done = NQD_copybits_stretch(gpr(3), gpr(4), gpr(5), gpr(6), gpr(7), gpr(8));
		cr().set((get_cr() & 0x0fffffff) | (done ? 0x20000000 : 0x80000000));
		break;
	}
	case NATIVE_SSSW: {					// r76, Gestalt 'SSSw': long f(long op, long a, long b, long c, long d)
		extern int32 VideoOverlayOp(uint32 op, uint32 a, uint32 b, uint32 c, uint32 d);
		// It calls Mac OS to put its pointer away (r78): what such a call
		// changes is put back
		const uint32 saved_lr = lr(), saved_ctr = ctr(), saved_sp = gpr(1), saved_r2 = gpr(2);
		const uint32 ret = (uint32)VideoOverlayOp(gpr(3), gpr(4), gpr(5), gpr(6), gpr(7));
		gpr(3) = ret;
		lr() = saved_lr; ctr() = saved_ctr; gpr(1) = saved_sp; gpr(2) = saved_r2;
		break;
	}
	case NATIVE_SSSH:					// r80, Gestalt 'SSSh': the same form as 'SSSw'; never waits, but ATTEND
		gpr(3) = (uint32)hw_appel(gpr(3), gpr(4), gpr(5), gpr(6), gpr(7));
		break;
	case NATIVE_RAVE_DISPATCH: {		// r72: a routine of the RAVE engine (rave/rave_dispatch.cpp);
		// its number is in r12 (the thunk), its arguments in r3-r8 and f1.
		// It may call Mac OS's code (Apple's own RAVE routine, a program's
		// notice routine): what such a call changes is put back.
		extern uint32_t RaveDispatchNative(uint32_t subop, uint32_t gpr_args[6], double *fpr1, uint32_t toc);
		extern uint32 GLGuestCall(uint32 number, uint32 *g, const double *f, uint32 sp, uint32 toc);
		const uint32 saved_lr = lr(), saved_ctr = ctr(), saved_sp = gpr(1), saved_r2 = gpr(2);
		if (gpr(12) >= 0x800) {			// r87: a call of Mac OS's own OpenGL (rave/gl_guest.cpp)
#if SSS_COMMON_ENGINE
			engine_take_fp();
#endif
			gpr(3) = GLGuestCall(gpr(12), &gpr(3), (const double *)&fpr(1), saved_sp, saved_r2);
#if SSS_COMMON_ENGINE
			engine_take_fp();
#endif
			lr() = saved_lr; ctr() = saved_ctr; gpr(1) = saved_sp; gpr(2) = saved_r2;
			break;
		}
		uint32_t args[6] = { gpr(3), gpr(4), gpr(5), gpr(6), gpr(7), gpr(8) };
#if SSS_COMMON_ENGINE
		engine_take_fp();
#endif
		double f1 = fpr(1);
		const uint32 ret = RaveDispatchNative(gpr(12), args, &f1, saved_r2);
		gpr(3) = ret;
#if SSS_COMMON_ENGINE
		engine_take_fp();					// (Mac OS's code has run in between, or not)
#endif
		fpr(1) = f1;
		lr() = saved_lr; ctr() = saved_ctr; gpr(1) = saved_sp; gpr(2) = saved_r2;
		break;
	}
	default: {
		// only from ShapeShiftShaver's own code in Mac memory (thunks), so
		// that code was overwritten: say so before quitting (was silent)
		char msg[256];
		snprintf(msg, sizeof(msg), "ShapeShiftShaver routine number %d (NATIVE_OP) does not exist "
				 "(PowerPC pc %08x, lr %08x): its own code in Mac memory was overwritten, "
				 "Mac OS cannot go on.", selector, pc(), lr());
		SetQuitReason(msg);
		ErrorAlert(msg);
		QuitEmulator();
		break;
	}
	}
	prof_where = prof_saved;

#if EMUL_TIME_STATS
	native_exec_time += (clock() - native_exec_start);
#endif
}

/*
 *  BlockMove and BlockMoveData for PowerPC callers by the host (0.1.46, B1)
 *
 *  Mac OS's own routines (ROM 1.6, exported by InterfaceLib) copy in
 *  PowerPC code, 4 to 32 bytes per turn; here the host's memmove does the
 *  copy (lab, 64 KB blocks: 3.0 GB/s through Mac OS's routine in the JIT,
 *  41 GB/s here). Only when both ranges lie in Mac RAM: anything else (low
 *  memory kept apart on Intel Macs, the ROM, the screen...) goes on to Mac
 *  OS's own routine, unchanged, and so does every other ROM. BlockMove
 *  (code may move) still ends in Mac OS's own cache flush, as its routine
 *  does: the JIT and the 68k DR emulator forget the old code there.
 *  Setting "nativeblockmove".
 */

uint64 bm_native_calls, bm_native_bytes, bm_macos_calls;	// profile

static inline bool bm_in_ram(uint32 a, uint32 n)
{
	return a - RAMBase < RAMSize && n <= RAMSize - (a - RAMBase);
}

// 1 = copied, 2 = nothing to copy (zero or negative count: Mac OS's routines
// copy nothing either), 0 = a range outside Mac RAM: Mac OS's routine copies
static int native_block_move(uint32 src, uint32 dst, uint32 count)
{
	const int32 n = (int32)count;
	if (n <= 0)
		return 2;
	if (!bm_in_ram(src, n) || !bm_in_ram(dst, n)) {
		bm_macos_calls++;
		return 0;
	}
	memmove(Mac2HostAddr(dst), Mac2HostAddr(src), n);
	bm_native_calls++;
	bm_native_bytes += n;
	return 1;
}

// At the end of start-up (PatchAfterStartup): point InterfaceLib's two
// transition vectors at small routines of ours. Mac OS's code stays where it
// is and still serves what we leave to it. Only ROM 1.6's routines (their
// place and first words checked), so an extension that replaced them, or
// another ROM, keeps its own.
void InstallNativeBlockMove(void)
{
	if (!PrefsFindBool("nativeblockmove"))
		return;
	static const struct { const char *name; uint32 rom_off, w0, w1; } r[2] = {
		{"\011BlockMove",     0x129efc, 0x2805000c, 0x4c842242},
		{"\015BlockMoveData", 0x129f54, 0x4c842242, 0x2b850020} };
	for (int i = 0; i < 2; i++) {
		const uint32 tv = FindLibSymbol("\014InterfaceLib", r[i].name);
		if (!tv)
			continue;
		const uint32 code = ReadMacInt32(tv);
		if (code != ROMBase + r[i].rom_off || ReadMacInt32(code) != r[i].w0 || ReadMacInt32(code + 4) != r[i].w1) {
			printf("BlockMove: Mac OS's %s left as it is (not ROM 1.6's)\n", r[i].name + 1);
			continue;
		}
		uint32 w[17], n = 0;
		if (i == 1) {								// BlockMoveData
			w[n++] = NativeOpcode(NATIVE_BLOCKMOVE_DATA);	// copy: cr0.eq
			w[n++] = 0x4d820020;					// beqlr
		} else {									// BlockMove
			const uint32 tail = ROMBase + 0x129f1c;	// Mac OS's cache flush, then its return
			w[n++] = NativeOpcode(NATIVE_BLOCKMOVE);	// copy: cr0.eq; nothing: gt; refused: lt
			w[n++] = 0x4d810020;					// bgtlr
			w[n++] = 0x4180002c;					// blt +44: Mac OS's routine
			w[n++] = 0x2805000c;					// cmplwi r5,12
			w[n++] = 0x4c810020;					// blelr: 12 bytes or less, no flush (as Mac OS)
			w[n++] = 0x7c0802a6;					// mflr r0: what Mac OS's routine
			w[n++] = 0x90810018;					// stw r4,24(r1)    saves before
			w[n++] = 0x90a1001c;					// stw r5,28(r1)    its flush
			w[n++] = 0x90010008;					// stw r0,8(r1)
			w[n++] = 0x3d800000 | (tail >> 16);		// lis r12,tail@h
			w[n++] = 0x618c0000 | (tail & 0xffff);	// ori r12,r12,tail@l
			w[n++] = 0x7d8903a6;					// mtctr r12
			w[n++] = 0x4e800420;					// bctr: flush (dest, count), return
		}
		w[n++] = 0x3d800000 | (code >> 16);			// lis r12,code@h
		w[n++] = 0x618c0000 | (code & 0xffff);		// ori r12,r12,code@l
		w[n++] = 0x7d8903a6;						// mtctr r12
		w[n++] = 0x4e800420;						// bctr: Mac OS's routine (r2 is its TOC)
		const uint32 t = SheepMem::ReserveProc(n * 4);
		for (uint32 k = 0; k < n; k++)
			WriteMacInt32(t + 4 * k, w[k]);
		FlushCodeCache(t, t + n * 4);
		WriteMacInt32(tv, t);
	}
}

/*
 *  Execute 68k subroutine (must be ended with EXEC_RETURN)
 *  This must only be called by the emul_thread when in EMUL_OP mode
 *  r->a[7] is unused, the routine runs on the caller's stack
 */

void Execute68k(uint32 pc, M68kRegisters *r)
{
	ppc_cpu->execute_68k(pc, r);
}

/*
 *  Execute 68k A-Trap from EMUL_OP routine
 *  r->a[7] is unused, the routine runs on the caller's stack
 */

void Execute68kTrap(uint16 trap, M68kRegisters *r)
{
	SheepVar proc_var(4);
	uint32 proc = proc_var.addr();
	WriteMacInt16(proc, trap);
	WriteMacInt16(proc + 2, M68K_RTS);
	Execute68k(proc, r);
}

/*
 *  Call MacOS PPC code
 */

uint32 call_macos(uint32 tvect)
{
	return ppc_cpu->execute_macos_code(tvect, 0, NULL);
}

uint32 call_macos1(uint32 tvect, uint32 arg1)
{
	const uint32 args[] = { arg1 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}

uint32 call_macos2(uint32 tvect, uint32 arg1, uint32 arg2)
{
	const uint32 args[] = { arg1, arg2 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}

uint32 call_macos3(uint32 tvect, uint32 arg1, uint32 arg2, uint32 arg3)
{
	const uint32 args[] = { arg1, arg2, arg3 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}

uint32 call_macos4(uint32 tvect, uint32 arg1, uint32 arg2, uint32 arg3, uint32 arg4)
{
	const uint32 args[] = { arg1, arg2, arg3, arg4 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}

uint32 call_macos5(uint32 tvect, uint32 arg1, uint32 arg2, uint32 arg3, uint32 arg4, uint32 arg5)
{
	const uint32 args[] = { arg1, arg2, arg3, arg4, arg5 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}

uint32 call_macos6(uint32 tvect, uint32 arg1, uint32 arg2, uint32 arg3, uint32 arg4, uint32 arg5, uint32 arg6)
{
	const uint32 args[] = { arg1, arg2, arg3, arg4, arg5, arg6 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}

uint32 call_macos7(uint32 tvect, uint32 arg1, uint32 arg2, uint32 arg3, uint32 arg4, uint32 arg5, uint32 arg6, uint32 arg7)
{
	const uint32 args[] = { arg1, arg2, arg3, arg4, arg5, arg6, arg7 };
	return ppc_cpu->execute_macos_code(tvect, sizeof(args)/sizeof(args[0]), args);
}


/*
 *  Gestalt 'SSSi' (0.1.59, asked by the GaiaVoyage probe): the address of a
 *  NUL-terminated ASCII string, at most 255 characters, valid all session:
 *  "ShapeShiftShaver <version> ; <host system, model, processor> ; <OS-arch>
 *  ; JIT|interpreter ; DR 68k on|off ; QD accel on|off" (the last since 0.1.65;
 *  new fields only ever go at the end). Programs can tell they run here and
 *  on what; on a real Mac the selector does not exist. Installed by
 *  PatchAfterStartup with NewGestalt and a 20-byte 68k function in the
 *  system heap (Pascal: OSErr f(OSType selector, long *response)).
 *
 *  Gestalt 'SSSw' (r76, asked by UX fixer; setting sssw, on): the TVECT of
 *  long f(long op, long a, long b, long c, long d), the routine that shows a
 *  dragged window's picture over the Mac's screen (SDL/video_sdl2.cpp,
 *  VideoOverlayOp; manual 6). Nothing runs unless a program calls it.
 *
 *  Gestalt 'SSSh' (r80; setting sssh, on): the same form of routine, for the
 *  web: a Mac program (Plume, PlumeWeb) asks a whole page, this computer makes
 *  the https connection with its own encryption and certificates. The module
 *  is Plume's (hote_web/, MIT, taken as it is: corrections are made in
 *  alollini/classic-mac-tools, commun/hote_web/); its contract: contrat.h.
 *  It checks every Mac address with hw_ram. Never in a log: addresses,
 *  headers, contents (Plume's key passes there); the profile counts.
 */
static unsigned char *hw_ram(void *, uint32_t a, uint32_t *n, int)	// a Mac address, *n bytes: ours, and how many follow
{
	if (a - RAMBase >= RAMSize)
		return NULL;
	if (*n > RAMSize - (a - RAMBase))
		*n = RAMSize - (a - RAMBase);
	return Mac2HostAddr(a);
}

static void hw_rest(void *)				// ATTEND: as our idle wait, one tick at most
{
	if (PrefsFindBool("idlewait"))
		idle_wait_us(17000);
}

// A Gestalt selector with a fixed answer; "extra" bytes follow the 24 of its
// function (their address is returned, 0 = no block)
static uint32 install_fixed_gestalt(uint32 selector, uint32 value, uint32 extra)
{
	static const uint8 proc[] = {
		0x20, 0x6f, 0x00, 0x04,			// movea.l	4(sp),a0		response
		0x20, 0xbc, 0, 0, 0, 0,			// move.l	#value,(a0)
		0x42, 0x6f, 0x00, 0x0c,			// clr.w	12(sp)			noErr
		0x20, 0x5f,						// movea.l	(sp)+,a0
		0x50, 0x8f,						// addq.l	#8,sp			selector, response
		0x4e, 0xd0						// jmp		(a0)
	};
	M68kRegisters r;
	r.d[0] = 24 + extra;
	Execute68kTrap(0xa71e, &r);			// NewPtrSysClear()
	const uint32 block = r.a[0];
	if (block == 0)
		return 0;
	Host2Mac_memcpy(block, proc, sizeof(proc));
	WriteMacInt32(block + 6, extra ? block + 24 : value);
	r.d[0] = selector;
	r.a[0] = block;
	Execute68kTrap(0xa3ad, &r);			// NewGestalt()
	D(bug("Gestalt '%c%c%c%c': %d\n", selector >> 24, selector >> 16, selector >> 8, selector, (int16)r.d[0]));
	return block + 24;
}

void InstallSSSGestalt(void)
{
#if PPC_ENABLE_JIT
	const bool jit = PrefsFindBool("jit");
#else
	const bool jit = false;
#endif
	const uint32 hook = ReadMacInt32(KernelDataAddr + 0x1a00);	// EmulatorData+0xa00: DR entry when on
	const bool dr = DREmulatorReady && hook - DR_EMULATOR_BASE < DR_EMULATOR_SIZE;
	// 0.1.65 (Gaia, DEMANDE 3): "; QD accel on|off", the QuickDraw hooks
	// (setting gfxaccel, installed at the same moment: gfxaccel.cpp)
	std::string s = std::string("ShapeShiftShaver " SSS_VERSION " ; ") + host_desc() + " ; "
		+ host_os_arch() + " ; " + engine_name(jit) + " ; DR 68k " + (dr ? "on" : "off")
		+ " ; QD accel " + (PrefsFindBool("gfxaccel") ? "on" : "off")
		// r73 (Gaia r27 names its one journal with them): our machine name, as in the profile's
		+ " ; RAVE " + (PrefsFindBool("raveaccel") ? "on" : "off") + " ; machine " + host_machine_label()
		// r82: what our 3D engine does to its pictures on the screen (RaveCheck undoes it)
		+ " ; 3D brightness " + std::to_string(PrefsFindInt32("ravebright")) + " %";
	if (s.size() > 255)			// (200 until r82: the Mac Pro's line has 201; Gaia, DEMANDE 13)
		s.resize(255);
	for (char &c : s)
		if ((unsigned char)c < 32 || (unsigned char)c > 126)
			c = '?';

	if (const uint32 text = install_fixed_gestalt(FOURCC('S','S','S','i'), 0, s.size() + 1))
		Host2Mac_memcpy(text, s.c_str(), s.size() + 1);
	if (PrefsFindBool("sssw"))
		install_fixed_gestalt(FOURCC('S','S','S','w'), NativeTVECT(NATIVE_SSSW), 0);
	if (PrefsFindBool("sssh")) {
		static const HwMac mac = { hw_ram, hw_rest, NULL };
		hw_brancher(&mac);				// (nothing is loaded before a program calls VERSION)
		install_fixed_gestalt(FOURCC('S','S','S','h'), NativeTVECT(NATIVE_SSSH), 0);
	}
}
