/* probe_core.h - portable engine of ShapeShift Probe (Mac OS and Linux simulator) */
#ifndef PROBE_CORE_H
#define PROBE_CORE_H

typedef struct { const char *name; long off; long count; int flags; } ProbeGroup;
#define PG_VEC   1      /* needs AltiVec */
#define PG_RISKY 2      /* may trap on some systems: run last */

extern const unsigned char probe_blob[];
extern const ProbeGroup probe_groups[];
extern const int probe_ngroups;
extern const long probe_ncases;

/* exec: patch the runner slot with insns[0..n-1], run it on ctx (BE bytes) */
typedef void (*ProbeExec)(void *user, unsigned char *ctx, const unsigned long *insns, int n);
typedef void (*ProbeOut)(void *user, const char *s, long len);

typedef struct {
    ProbeExec exec;
    ProbeOut out;
    void *user;
    int vec;            /* 1 = AltiVec runner: VRs and VSCR are compared too */
    const char *eol;    /* "\r" on Mac OS, "\n" in the simulator */
} ProbeEnv;

void probe_init(void);
long probe_first_id(int g);
unsigned long probe_blob_crc(void);
long probe_run_group(ProbeEnv *e, int g, unsigned char *ctx);   /* ctx: 32-byte aligned */
char *probe_hex8(char *d, unsigned long v);
char *probe_dec(char *d, long v);
#endif
