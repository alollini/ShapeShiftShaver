/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: the translator (epicycle/jit_x86_64.c) as ordinary code. On macOS hvf_x86_64.c can also run it inside
 * a virtual machine (Intel VT-x) and answers the questions below; here there is none, on any system. */
#include <cpuid.h>
#include <pthread.h>
#define pt_hv_protect protect_and_forget
/* The table of regions is asked for every page that the translator learns, a million times a second when a window moves.
 * With one processor only its own thread comes here, and the lock would cost more than the answer. */
#define pthread_mutex_lock(m) (num_cpus > 1 ? pthread_mutex_lock(m) : 0)
#define pthread_mutex_unlock(m) (num_cpus > 1 ? pthread_mutex_unlock(m) : 0)
#include "../epicycle/exec_interp_stub.c"
#undef pt_hv_protect

/* The page that holds [ra, ra+n), as the processor may use it now, or NULL. Upstream shows the processor the card's memory
 * ("fast VRAM") through the virtual machine alone: without it, each access went to the device. translator.c asks here. */
uint8_t *pp_view(uint32_t ra, uint32_t n, int write) {
    uint8_t *p = NULL;
    pthread_mutex_lock(&region_lock);
    for (int i = 0; i < PT_INTERP_MAX_REGIONS && !p; i++) {
        const PtInterpRegion *r = &regions[i];
        if (r->active && ra >= r->base && (uint64_t)ra - r->base + n <= r->size) {
            uint32_t at = ra - r->base, last = (at + n - 1) / PT_INTERP_PAGE_SIZE, page = at / PT_INTERP_PAGE_SIZE;
            while (page <= last && r->page_prot[page] & (write ? 2 : 1))
                page++;
            if (page <= last)
                break;
            p = (uint8_t *)r->host + at;
        }
    }
    pthread_mutex_unlock(&region_lock);
    return p;
}
/* Rights that only grow leave nothing wrong in what the processors remember of the pages: they need not forget it all. A
 * drawing program opens the card's memory 16 KB at a time, 60 times a second. */
int pt_hv_protect(uint64_t ipa, uint64_t size, unsigned prot) {
    int grown = 0;
    pthread_mutex_lock(&region_lock);
    for (int i = 0; i < PT_INTERP_MAX_REGIONS && !grown; i++) {
        PtInterpRegion *r = &regions[i];
        if (!size || !r->active || ipa < r->base || ipa - r->base + size > r->size || (ipa | size) % PT_INTERP_PAGE_SIZE)
            continue;
        size_t page = (size_t)((ipa - r->base) / PT_INTERP_PAGE_SIZE), end = page + (size_t)(size / PT_INTERP_PAGE_SIZE);
        grown = 1;
        for (size_t k = page; k < end; k++)
            grown &= !(r->page_prot[k] & ~prot);
        for (size_t k = page; k < end && grown; k++)
            r->page_prot[k] = (uint8_t)(prot & 3);
    }
    pthread_mutex_unlock(&region_lock);
    return grown ? 0 : protect_and_forget(ipa, size, prot);
}

/* The clock in translated code. Mac OS X reads it several times at each system call, interrupt and change of program, and
 * each reading went to the interpreter: 200 ns. The processor's own counter, read in place, takes 10. The translator asks
 * here, whenever it comes back to C, what the counter means: time = mat_base + (counter - tsc_base) * mul / 2^32. The
 * system's clock is asked again every 2^21 turns of the counter, a millisecond, and between two such times the counter goes
 * a millionth too slowly: the clock never has to step back. mul 0: not known yet, or a counter that is not steady. */
enum { TSC_TURN = 1 << 21, TSC_LIMIT = 1 << 26 }; /* TSC_LIMIT: the same in translator.c */
static uint64_t counter(void) {
    uint32_t low, high;
    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    return (uint64_t)high << 32 | low;
}
#ifdef __APPLE__
int pp_rosetta(void); /* mac.m */
#else
#define pp_rosetta() 0
#endif
static int counter_is_steady(void) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    char name[32] = "";
    FILE *f = fopen("/sys/devices/system/clocksource/clocksource0/current_clocksource", "r");
    if (f) { /* Linux has watched it: with one of these chosen instead, the processors' counters do not agree */
        (void)!fgets(name, sizeof name, f);
        fclose(f);
    }
    if (strstr(name, "hpet") || strstr(name, "acpi") || strstr(name, "jiffies"))
        return 0;
    return pp_rosetta() || (__get_cpuid(0x80000007, &a, &b, &c, &d) && d & 256); /* the same speed always, asleep or not */
}
void pt_x64_hvf_get_tsc_cal(uint64_t *tsc_base, uint64_t *mat_base, uint64_t *mul) {
    static _Thread_local struct { /* each emulated processor has its thread */
        uint64_t t, m, mul, rate, far_t, far_m;
    } own;
    static int steady = -1;
    if (steady < 0)
        steady = counter_is_steady();
    uint64_t t = counter(), gone = t - own.t;
    if (steady && gone > TSC_TURN) {
        uint64_t m = pt_hv_cntvct(), told = own.m + (((gone < TSC_LIMIT ? gone : TSC_LIMIT) * own.mul) >> 32), far = t - own.far_t;
        if (counter() - t < 4096) { /* else this thread was stopped between the two: next time */
            if (far >> (own.rate ? 31 : 28)) { /* the counter's speed: after 0.1 s, then every second */
                uint64_t now = far >> 33 || !own.far_t ? 0 : (uint64_t)(((unsigned __int128)(m - own.far_m) << 32) / far);
                if (now && (!own.rate || (now > own.rate - (own.rate >> 10) && now < own.rate + (own.rate >> 10))))
                    own.rate = now;
                own.far_t = t, own.far_m = m;
            }
            int ahead = own.mul && told > m; /* slower for a while, but never back */
            own.t = t, own.m = ahead ? told : m, own.mul = own.rate - (own.rate >> (ahead ? 3 : 20));
        }
    }
    *tsc_base = own.t, *mat_base = own.m, *mul = own.mul;
}

void pt_hv_set_disabled(int off) { (void)off; }
int pt_x64_hvf_active(void) { return 0; }
int pt_x64_hvf_has_fma3(void) { return 0; }
int pt_x64_hvf_has_pcid(void) { return 0; }
int pt_x64_hvf_has_invpcid(void) { return 0; }
void pt_x64_hvf_set_flush_tramp(uint64_t gva, uint32_t len) { (void)gva, (void)len; }
void pt_x64_hvf_flush_counts(uint64_t *a, uint64_t *b, uint64_t *c) { *a = *b = *c = 0; }
void pt_x64_hvf_pool_counts(uint64_t *a, uint64_t *b, uint64_t *c) { *a = *b = *c = 0; }
uint64_t pt_x64_hvf_direct_mmio_count(void) { return 0; }
void *pt_x64_hvf_code_buf(size_t *size, int64_t *delta) { return (void)size, (void)delta, NULL; }
void *pt_x64_hvf_l2_buf(const CPU *c, uint64_t *gva) { return (void)c, (void)gva, NULL; }
uint64_t pt_x64_hvf_cpu_gva(const CPU *c) { return (void)c, 0; }
uint64_t pt_x64_hvf_shared_gva(const CPU *c, void **host) { return (void)c, (void)host, 0; }
void pt_x64_hvf_notify_mmu(CPU *c, int all, int tlbie) { (void)c, (void)all, (void)tlbie; }
void pt_x64_hvf_queue_tlbie(const CPU *c, uint32_t set, int all) { (void)c, (void)set, (void)all; }
void pt_x64_hvf_tlbsync(CPU *c) { (void)c; }
int pt_x64_hvf_enter(CPU *c, uint64_t gva, int64_t budget) { return (void)c, (void)gva, (void)budget, -1; }
void pt_x64_hvf_kick(const CPU *c) { (void)c; }
