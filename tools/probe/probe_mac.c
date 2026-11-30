/* probe_mac.c - ShapeShift Probe, Mac OS 8.6 to 9.2.2 (PowerPC), built with Retro68.
   Runs 16,200 single-instruction tests (integer, FPU, AltiVec), a BlockMoveData
   test and a small speed test, and writes everything to a text file next to
   the application (and a copy at the root of an emulator's "Unix"/"Host"
   shared volume if one is mounted). Same results on real hardware and on
   ShapeShiftShaver let us compare the three: hardware, manual, emulator. */
#include <Files.h>
#include <Gestalt.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Processes.h>
#include <Timer.h>
#include <stdio.h>
#include <string.h>
#include "probe_core.h"
#include "runner_code.h"

#define VERSION "1.1"
#define BUF_SIZE (600L * 1024)

static unsigned char *g_code;            /* writable copy of the runner */
static unsigned long g_tv[2];            /* TVector: code address, TOC */
static int g_slot, g_words;
static char *g_buf;                      /* text not yet written */
static long g_len;
static short g_ref[2] = {0, 0};          /* open result files */

/* ---- output ------------------------------------------------------------------ */
static void flush_out(void)
{
    int i;
    for (i = 0; i < 2; i++)
        if (g_ref[i]) {
            long n = g_len;
            FSWrite(g_ref[i], &n, g_buf);
        }
    g_len = 0;
}

static void out_cb(void *user, const char *s, long n)
{
    (void)user;
    if (g_len + n > BUF_SIZE) flush_out();
    memcpy(g_buf + g_len, s, n);
    g_len += n;
}

static void outs(const char *s) { out_cb(0, s, (long)strlen(s)); }

static void outkv(const char *key, unsigned long v)       /* " key=hex" */
{
    char t[16], *d = t;
    outs(" "); outs(key); outs("=");
    d = probe_hex8(d, v); *d = 0; outs(t);
}

static void outdec(long v) { char t[16]; *probe_dec(t, v) = 0; outs(t); }

/* folder of this application (the default directory is not always it) */
static short g_vref;
static long g_dir;

static void find_app_folder(void)
{
    ProcessSerialNumber psn;
    ProcessInfoRec info;
    FSSpec app;
    memset(&info, 0, sizeof info);
    info.processInfoLength = sizeof info;
    info.processAppSpec = &app;
    if (GetCurrentProcess(&psn) == noErr && GetProcessInformation(&psn, &info) == noErr) {
        g_vref = app.vRefNum;
        g_dir = app.parID;
    }
}

static OSErr open_out(const char *path, short vref, long dir, short *ref)
{
    Str255 name;
    FSSpec spec;
    OSErr err;
    int n = (int)strlen(path);
    name[0] = (unsigned char)n;
    memcpy(name + 1, path, n);
    err = FSMakeFSSpec(vref, dir, name, &spec);
    if (err != noErr && err != fnfErr) return err;
    if (err == noErr) FSpDelete(&spec);
    err = FSpCreate(&spec, 'ttxt', 'TEXT', 0);
    if (err != noErr) return err;
    return FSpOpenDF(&spec, fsRdWrPerm, ref);
}

/* ---- running one case ---------------------------------------------------------- */
static void flush_code(unsigned char *p, long len)
{
    unsigned long a, e = (unsigned long)p + len;
    for (a = (unsigned long)p & ~31UL; a < e; a += 32) __asm__ volatile("dcbst 0,%0" : : "r"(a) : "memory");
    __asm__ volatile("sync" : : : "memory");
    for (a = (unsigned long)p & ~31UL; a < e; a += 32) __asm__ volatile("icbi 0,%0" : : "r"(a) : "memory");
    __asm__ volatile("sync\n\tisync" : : : "memory");
}

static void mac_exec(void *user, unsigned char *ctx, const unsigned long *insns, int n)
{
    unsigned long *slot = (unsigned long *)g_code + g_slot;
    int i;
    (void)user;
    for (i = 0; i < SLOT_WORDS; i++) slot[i] = i < n ? insns[i] : 0x60000000UL;   /* nop */
    /* flush the WHOLE runner, not just the slot: emulators with the cached-block
       bug (see smc_test) then still run the new instruction */
    flush_code(g_code, g_words * 4);
    MakeDataExecutable(g_code, g_words * 4);     /* the official way; emulators hook it */
    ((void (*)(unsigned char *))(void *)g_tv)(ctx);
}

/* ---- small checks outside the instruction tests --------------------------------- */
/* Microseconds is in InterfaceLib but not declared by the Multiversal headers */
typedef struct { unsigned long hi, lo; } UWide;
extern void Microseconds(UWide *t);

static unsigned long usec(void)
{
    UWide w;
    Microseconds(&w);
    return w.lo;
}

static void bench(void)
{
    volatile unsigned long x = 1, y = 0;
    volatile double a = 1.0, b = 2.0;
    static unsigned long src[4096], dst[4096];
    unsigned long t0, i, j, sum = 0;

    t0 = usec();
    for (i = 0; i < 20000000UL; i++) { x = x * 1103515245UL + 12345UL; y ^= x >> 7; }
    outs("# bench int20M"); outkv("us", usec() - t0);
    t0 = usec();
    for (i = 0; i < 4000000UL; i++) { a = a * 0.9999999 + 0.5; b = b / 1.0000001 + a; }
    outs(" fp4M"); outkv("us", usec() - t0);
    t0 = usec();
    for (j = 0; j < 400; j++) for (i = 0; i < 4096; i++) dst[i] = src[i] + j;
    for (i = 0; i < 4096; i++) sum += dst[i];            /* keeps the loop alive */
    outs(" mem6MB"); outkv("us", usec() - t0); outkv("chk", sum + (y & 0));
    outs("\r");
}

/* BlockMoveData against a byte-by-byte reference, incl. overlaps (Mac OS 9 may
   use AltiVec for it on a G4, so emulator vector bugs show up here) */
static unsigned char bm_buf[2600], bm_ref[2600];
static long bm_calls, bm_errors;

static void bm_one(long s, long d, long len)
{
    long lo = (s < d ? s : d) - 16, hi = (s > d ? s : d) + len + 16, k;
    for (k = lo; k < hi; k++) bm_buf[k] = bm_ref[k] = (unsigned char)(k * 13 + len);
    BlockMoveData(bm_buf + s, bm_buf + d, len);
    if (d > s) for (k = len - 1; k >= 0; k--) bm_ref[d + k] = bm_ref[s + k];
    else for (k = 0; k < len; k++) bm_ref[d + k] = bm_ref[s + k];
    bm_calls++;
    for (k = lo; k < hi; k++)
        if (bm_buf[k] != bm_ref[k]) {
            if (bm_errors++ < 8) {
                outs("bm"); outkv("len", len); outkv("src", s); outkv("dst", d); outkv("bad", k); outs("\r");
            }
            return;
        }
}

static void blockmove_test(void)
{
    static const short extra[] = {48, 63, 64, 65, 96, 127, 128, 129, 200, 255, 256, 257, 511, 512, 513, 1000};
    unsigned long t0 = usec();
    int li, so, k;
    for (li = 0; li < 41 + (int)(sizeof extra / sizeof extra[0]); li++) {
        long len = li < 41 ? li : extra[li - 41];
        for (so = 0; so < 16; so++) {
            long s = 200 + so;
            for (k = -17; k <= 17; k++) if (k) bm_one(s, s + k, len);          /* overlapping */
            for (k = 0; k < 16; k++) bm_one(s, s + len + 32 + k, len);         /* separate */
        }
    }
    outs("# blockmovedata"); outkv("calls", bm_calls); outkv("errors", bm_errors); outkv("us", usec() - t0); outs("\r");
}

/* Code patched in the middle of a routine that already ran, then flushed for
   that word only (dcbst/icbi/isync + MakeDataExecutable): real hardware runs
   the new instruction; an emulator with the cached-block bug runs the old one. */
static void smc_test(unsigned long toc)
{
    static unsigned long code[8 + 8], tv[2];
    unsigned long *c = (unsigned long *)(((unsigned long)code + 31) & ~31UL);
    unsigned long first, after;
    int i;
    c[0] = 0x38600000UL;                       /* li r3,0 */
    for (i = 1; i < 6; i++) c[i] = 0x60000000UL; /* nop; c[4] is the slot */
    c[6] = 0x4E800020UL;                       /* blr */
    flush_code((unsigned char *)c, 28);
    MakeDataExecutable(c, 28);
    tv[0] = (unsigned long)c; tv[1] = toc;
    first = ((unsigned long (*)(void))(void *)tv)();
    c[4] = 0x38600007UL;                       /* slot := li r3,7 */
    flush_code((unsigned char *)&c[4], 4);
    MakeDataExecutable(&c[4], 4);
    after = ((unsigned long (*)(void))(void *)tv)();
    outs("# smc mid-block"); outkv("first", first); outkv("after", after);
    outs(after == 7 ? " ok\r" : " STALE\r");
}

static unsigned long read_fpscr(void)
{
    double f;
    union { double d; unsigned long w[2]; } u;
    __asm__ volatile("mffs %0" : "=f"(f));
    u.d = f;
    return u.w[1];
}

static unsigned long read_vscr(unsigned long toc)
{
    static unsigned long code[3 + 8], v[8], tv[2];
    unsigned long *c = (unsigned long *)(((unsigned long)code + 31) & ~31UL);
    unsigned long *p = (unsigned long *)(((unsigned long)v + 15) & ~15UL);
    c[0] = 0x10000604UL;     /* mfvscr v0 */
    c[1] = 0x7C0019CEUL;     /* stvx v0,0,r3 */
    c[2] = 0x4E800020UL;     /* blr */
    flush_code((unsigned char *)c, 12);
    MakeDataExecutable(c, 12);
    tv[0] = (unsigned long)c; tv[1] = toc;
    ((void (*)(unsigned long *))(void *)tv)(p);
    return p[3];
}

/* ---- main -------------------------------------------------------------------- */
int main(void)
{
    long sysv = 0, mach = 0, cput = 0, ppcf = 0, pclk = 0, bclk = 0, ram = 0;
    int vec, g;
    unsigned long toc, t0;
    unsigned char *ctxmem, *ctx;
    char fname[64], path[96];
    DateTimeRec dt;
    unsigned long secs;

    printf("ShapeShift Probe " VERSION "\n");
    Gestalt('sysv', &sysv); Gestalt('mach', &mach); Gestalt('cput', &cput); Gestalt('ppcf', &ppcf);
    Gestalt('pclk', &pclk); Gestalt('bclk', &bclk); Gestalt('ram ', &ram);
    vec = (ppcf >> 4) & 1;                       /* gestaltPowerPCHasVectorInstructions */
    printf("System %lx, CPU %lx, AltiVec %s\n", (unsigned long)sysv, (unsigned long)cput, vec ? "yes" : "no");

    g_buf = (char *)NewPtr(BUF_SIZE);
    ctxmem = (unsigned char *)NewPtr(CTX_SIZE + 32);
    g_code = (unsigned char *)NewPtr(RUNNER_VEC_WORDS * 4 + 32);
    if (!g_buf || !ctxmem || !g_code) {
        printf("Not enough memory: give the application more memory (Get Info).\nPress Return to quit.\n");
        getchar();
        return 1;
    }
    ctx = (unsigned char *)(((unsigned long)ctxmem + 31) & ~31UL);
    g_code = (unsigned char *)(((unsigned long)g_code + 31) & ~31UL);
    if (vec) { memcpy(g_code, runner_vec, RUNNER_VEC_WORDS * 4); g_slot = RUNNER_VEC_SLOT; g_words = RUNNER_VEC_WORDS; }
    else     { memcpy(g_code, runner_scl, RUNNER_SCL_WORDS * 4); g_slot = RUNNER_SCL_SLOT; g_words = RUNNER_SCL_WORDS; }
    flush_code(g_code, RUNNER_VEC_WORDS * 4);
    MakeDataExecutable(g_code, RUNNER_VEC_WORDS * 4);
    __asm__ volatile("mr %0,2" : "=r"(toc));
    g_tv[0] = (unsigned long)g_code;
    g_tv[1] = toc;

    GetDateTime(&secs);
    SecondsToDate(secs, &dt);
    sprintf(fname, "Probe %02d%02d-%02d%02d%02d.txt", dt.month, dt.day, dt.hour, dt.minute, dt.second);
    find_app_folder();
    if (open_out(fname, g_vref, g_dir, &g_ref[0]) != noErr) {
        printf("Cannot create %s next to the application (locked disk?).\nPress Return to quit.\n", fname);
        getchar();
        return 1;
    }
    {   /* copy on an emulator's shared volume, if mounted */
        static const char *vols[] = {"Unix", "Host", "My Computer"};
        int i;
        for (i = 0; i < 3 && !g_ref[1]; i++) {
            sprintf(path, "%s:%s", vols[i], fname);
            if (open_out(path, 0, 0, &g_ref[1]) != noErr) g_ref[1] = 0;   /* full path */
            else printf("Copy on volume \"%s\"\n", vols[i]);
        }
    }

    outs("# ShapeShift Probe " VERSION "\r");
    outs("# gestalt"); outkv("sysv", sysv); outkv("mach", mach); outkv("cput", cput); outkv("ppcf", ppcf);
    outkv("pclk", pclk); outkv("bclk", bclk); outkv("ram", ram); outs("\r");
    outs("# start"); outkv("fpscr", read_fpscr()); if (vec) outkv("vscr", read_vscr(toc));
    outs(" cases="); outdec(probe_ncases); outkv("crc", probe_blob_crc()); outs("\r");
    flush_out();

    printf("Speed test...\n");
    bench();
    printf("BlockMoveData test...\n");
    blockmove_test();
    smc_test(toc);
    flush_out();

    probe_init();
    for (g = 0; g < probe_ngroups; g++) {
        ProbeEnv env;
        long n;
        env.exec = mac_exec; env.out = out_cb; env.user = 0; env.vec = vec; env.eol = "\r";
        if ((probe_groups[g].flags & PG_VEC) && !vec) continue;
        printf("%-10s %5ld cases... ", probe_groups[g].name, probe_groups[g].count);
        fflush(stdout);
        outs("## "); outs(probe_groups[g].name); outs("\r");
        flush_out();                         /* if a group crashes, earlier ones are on disk */
        t0 = usec();
        n = probe_run_group(&env, g, ctx);
        outs("# end"); outkv("us", usec() - t0); outs("\r");
        flush_out();
        printf("%s\n", n < 0 ? "ERROR" : "ok");
    }
    outs("# done\r");
    flush_out();
    FSClose(g_ref[0]);
    if (g_ref[1]) FSClose(g_ref[1]);
    FlushVol(0, 0);
    printf("Done. Results in \"%s\" next to this application.\nPress Return to quit.\n", fname);
    getchar();
    return 0;
}
