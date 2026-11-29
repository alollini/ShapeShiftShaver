/* probe_core.c - decodes the case blob, builds each test state, runs it and
   prints what changed. Pure C, big-endian byte handling, no libc formatting:
   compiles the same for Mac OS (Retro68) and Linux (simulator check). */
#include <string.h>
#include "probe_core.h"
#define RUNNER_OFFSETS_ONLY
#include "runner_code.h"

enum { K_GPR, K_FPR, K_VR, K_CR, K_XER, K_LR, K_CTR, K_FPSCR, K_VSCR, K_MEM };
#define SEC CTX_OUT                    /* size of one section */

static unsigned char bg_in[SEC];       /* background input state */
static unsigned char bg_mem[CTX_MEMSZ];
static unsigned char memin[CTX_MEMSZ];
static char line[1600];

static void put32(unsigned char *p, unsigned long v)
{ p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static unsigned long get32(const unsigned char *p)
{ return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3]; }

/* keep in sync with background() in compare.py */
void probe_init(void)
{
    int i, w;
    memset(bg_in, 0, sizeof bg_in);
    for (i = 0; i < 32; i++) {
        put32(bg_in + CTX_GPR + 4 * i, (0x9E3779B9UL * (unsigned long)(i + 1)) & 0xFFFFFFFFUL);
        put32(bg_in + CTX_FPR + 8 * i, 0x3FF00000UL + ((unsigned long)i << 14));
        put32(bg_in + CTX_FPR + 8 * i + 4, (0x7F4A7C15UL * (unsigned long)(i + 1)) & 0xFFFFFFFFUL);
        for (w = 0; w < 4; w++)
            put32(bg_in + CTX_VR + 16 * i + 4 * w,
                  ((0x9E3779B9UL * (unsigned long)(i + 1)) ^ (0x85EBCA6BUL * (unsigned long)(w + 1))) & 0xFFFFFFFFUL);
    }
    put32(bg_in + CTX_LR, 0x0000ABC0UL);
    put32(bg_in + CTX_CTR, 0x00000100UL);
    put32(bg_in + CTX_VSCR + 12, 0x00010000UL);          /* NJ = 1 */
    for (i = 0; i < CTX_MEMSZ; i++) bg_mem[i] = (unsigned char)((i * 37 + 11) & 0xFF);
}

char *probe_hex8(char *d, unsigned long v)
{
    static const char hx[] = "0123456789abcdef";
    int i;
    for (i = 7; i >= 0; i--) { d[i] = hx[v & 15]; v >>= 4; }
    return d + 8;
}

char *probe_dec(char *d, long v)
{
    char t[12]; int n = 0;
    if (v < 0) { *d++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    return d;
}

static char *str(char *d, const char *s) { while (*s) *d++ = *s++; return d; }
static char *reg(char *d, const char *pre, int n)
{ d = str(d, pre); return probe_dec(d, n); }

/* CRC-32 of the case data: proves every machine ran the same cases */
unsigned long probe_blob_crc(void)
{
    unsigned long crc = 0xFFFFFFFFUL, n = (unsigned long)probe_groups[probe_ngroups - 1].off, i;
    const unsigned char *p = probe_blob;
    long k;
    for (k = 0; k < probe_groups[probe_ngroups - 1].count; k++) {      /* end of last record */
        int ni = p[n], no = p[n + 1], j;
        n += 2 + 4 * ni;
        for (j = 0; j < no; j++) {
            int kind = p[n];
            n += 2 + (kind == K_FPR ? 8 : (kind == K_VR || kind == K_MEM) ? 16 : 4);
        }
    }
    for (i = 0; i < n; i++) {
        int b;
        crc ^= p[i];
        for (b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1)));
    }
    return crc ^ 0xFFFFFFFFUL;
}

long probe_first_id(int g)
{
    long id = 0; int i;
    for (i = 0; i < g; i++) id += probe_groups[i].count;
    return id;
}

long probe_run_group(ProbeEnv *e, int g, unsigned char *ctx)
{
    const ProbeGroup *gr = &probe_groups[g];
    const unsigned char *p = probe_blob + gr->off;
    unsigned char *in = ctx + CTX_IN, *out = ctx + CTX_OUT, *mem = ctx + CTX_MEM;
    unsigned long insns[4];
    long k, id = probe_first_id(g);
    int i, j;

    if ((gr->flags & PG_VEC) && !e->vec) return 0;
    for (k = 0; k < gr->count; k++, id++) {
        int ni = p[0], no = p[1];
        char *d = line;
        p += 2;
        for (i = 0; i < ni; i++, p += 4) insns[i] = get32(p);
        memcpy(in, bg_in, SEC);
        memcpy(memin, bg_mem, CTX_MEMSZ);
        for (i = 0; i < no; i++) {
            int kind = p[0], idx = p[1];
            p += 2;
            switch (kind) {
            case K_GPR:   memcpy(in + CTX_GPR + 4 * idx, p, 4); p += 4; break;
            case K_FPR:   memcpy(in + CTX_FPR + 8 * idx, p, 8); p += 8; break;
            case K_VR:    memcpy(in + CTX_VR + 16 * idx, p, 16); p += 16; break;
            case K_CR:    memcpy(in + CTX_CR, p, 4); p += 4; break;
            case K_XER:   memcpy(in + CTX_XER, p, 4); p += 4; break;
            case K_LR:    memcpy(in + CTX_LR, p, 4); p += 4; break;
            case K_CTR:   memcpy(in + CTX_CTR, p, 4); p += 4; break;
            case K_FPSCR: memcpy(in + CTX_FPSCRD + 4, p, 4); p += 4; break;
            case K_VSCR:  memcpy(in + CTX_VSCR + 12, p, 4); p += 4; break;
            case K_MEM:   memcpy(memin + 16 * idx, p, 16); p += 16; break;
            default:      return -1;                       /* corrupt blob */
            }
        }
        memcpy(mem, memin, CTX_MEMSZ);
        memset(out, 0xEE, SEC);                            /* poison: shows unwritten fields */
        e->exec(e->user, ctx, insns, ni);

        d = probe_dec(d, id); *d++ = ' ';
        d = probe_hex8(d, insns[0]);
        d = str(d, " cr="); d = probe_hex8(d, get32(out + CTX_CR));
        d = str(d, " xer="); d = probe_hex8(d, get32(out + CTX_XER));
        d = str(d, " fs="); d = probe_hex8(d, get32(out + CTX_FPSCRD + 4));
        if (e->vec) { d = str(d, " vs="); d = probe_hex8(d, get32(out + CTX_VSCR + 12)); }
        for (i = 0; i < 30; i++) {
            if (i == 1) continue;
            if (memcmp(out + CTX_GPR + 4 * i, in + CTX_GPR + 4 * i, 4)) {
                d = reg(d, " r", i); *d++ = '='; d = probe_hex8(d, get32(out + CTX_GPR + 4 * i));
            }
        }
        if (get32(out + CTX_GPR + 4 * 30)) { d = str(d, " r30=+"); d = probe_hex8(d, get32(out + CTX_GPR + 4 * 30)); }
        if (memcmp(out + CTX_LR, in + CTX_LR, 4)) { d = str(d, " lr="); d = probe_hex8(d, get32(out + CTX_LR)); }
        if (memcmp(out + CTX_CTR, in + CTX_CTR, 4)) { d = str(d, " ctr="); d = probe_hex8(d, get32(out + CTX_CTR)); }
        for (i = 0; i < 32; i++)
            if (memcmp(out + CTX_FPR + 8 * i, in + CTX_FPR + 8 * i, 8)) {
                d = reg(d, " f", i); *d++ = '=';
                d = probe_hex8(d, get32(out + CTX_FPR + 8 * i)); d = probe_hex8(d, get32(out + CTX_FPR + 8 * i + 4));
            }
        if (e->vec)
            for (i = 0; i < 32; i++)
                if (memcmp(out + CTX_VR + 16 * i, in + CTX_VR + 16 * i, 16)) {
                    d = reg(d, " v", i); *d++ = '=';
                    for (j = 0; j < 4; j++) d = probe_hex8(d, get32(out + CTX_VR + 16 * i + 4 * j));
                }
        for (i = 0; i < CTX_MEMSZ / 16; i++)
            if (memcmp(mem + 16 * i, memin + 16 * i, 16)) {
                d = reg(d, " m", i); *d++ = '=';
                for (j = 0; j < 4; j++) d = probe_hex8(d, get32(mem + 16 * i + 4 * j));
            }
        d = str(d, e->eol);
        e->out(e->user, line, (long)(d - line));
    }
    return gr->count;
}
