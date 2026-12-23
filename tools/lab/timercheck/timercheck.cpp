/*
 *  timercheck (r79): the timer thread of timer.cpp alone. With -DLINUX as on
 *  Linux; without, the Mac's (PRECISE_TIMING_MACH) run on Linux. Apple's calls are made here from pthreads, with their rules:
 *  thread_abort() ends a clock_sleep() in progress and does nothing to a
 *  thread that is not in one; a semaphore's signals are counted.
 *  timercheck.sh builds it with the timer.cpp of the tree, or of any commit.
 */
#define __MACH__ 1
#define HAVE_PTHREADS 1
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <assert.h>

typedef uint8_t uint8; typedef uint16_t uint16; typedef int16_t int16;
typedef uint32_t uint32; typedef int32_t int32; typedef uint64_t uint64; typedef int64_t int64;

// ---- Mach, from pthreads
typedef int kern_return_t;
enum { KERN_SUCCESS = 0, KERN_ABORTED = 14, KERN_OPERATION_TIMED_OUT = 49 };
struct mach_timespec_t { unsigned tv_sec; int tv_nsec; };
static uint64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ULL + t.tv_nsec; }
static void cond_init(pthread_cond_t *c)
{
	pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(c, &a);
}
struct sem { pthread_mutex_t m; pthread_cond_t c; int n; };
typedef sem *semaphore_t;
static int mach_task_self(void) { return 0; }
enum { SYNC_POLICY_FIFO, REALTIME_CLOCK, TIME_ABSOLUTE };
static void semaphore_create(int, semaphore_t *s, int, int n) { *s = new sem; pthread_mutex_init(&(*s)->m, NULL); cond_init(&(*s)->c); (*s)->n = n; }
static void semaphore_destroy(int, semaphore_t) {}
static void semaphore_signal(semaphore_t s) { pthread_mutex_lock(&s->m); s->n++; pthread_cond_signal(&s->c); pthread_mutex_unlock(&s->m); }
static kern_return_t sem_until(semaphore_t s, uint64 until)
{
	struct timespec t = { (time_t)(until / 1000000000), (long)(until % 1000000000) };
	int r = 0;
	pthread_mutex_lock(&s->m);
	while (s->n == 0 && r != ETIMEDOUT) r = pthread_cond_timedwait(&s->c, &s->m, &t);
	const bool got = s->n > 0;
	if (got) s->n--;
	pthread_mutex_unlock(&s->m);
	return got ? KERN_SUCCESS : KERN_OPERATION_TIMED_OUT;
}
static kern_return_t semaphore_wait(semaphore_t s) { return sem_until(s, 4000000000000000000ULL); }
// The few instructions between reading the time to sleep until and sleeping:
// made longer (WINDOW microseconds), or a run of days would be needed
static uint64 window_ns;
static void window(void) { const uint64 t = now_ns() + window_ns; while (window_ns && now_ns() < t) ; }
static kern_return_t semaphore_timedwait(semaphore_t s, mach_timespec_t t) { window(); return sem_until(s, now_ns() + t.tv_sec * 1000000000ULL + t.tv_nsec); }
static uint64 signals;		// how often the timer thread was woken
static int cond_signal_counted(pthread_cond_t *c) { signals++; return pthread_cond_signal(c); }
static int pthread_cond_timedwait_relative_np(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *left)
{
	const uint64 until = now_ns() + left->tv_sec * 1000000000ULL + left->tv_nsec;
	struct timespec t = { (time_t)(until / 1000000000), (long)(until % 1000000000) };
	window();
	return pthread_cond_timedwait(c, m, &t);
}
typedef int clock_serv_t;
typedef pthread_t thread_act_t;
static int mach_host_self(void) { return 0; }
static void host_get_clock_service(int, int, clock_serv_t *) {}
static pthread_mutex_t zm = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t zc; static bool sleeping, aborted;
static uint64 lost;		// thread_abort() with nobody asleep
static kern_return_t clock_sleep(clock_serv_t, int, mach_timespec_t t, void *)	// t: a copy, as Apple's
{
	const uint64 until = t.tv_sec * 1000000000ULL + t.tv_nsec;
	struct timespec a = { (time_t)(until / 1000000000), (long)(until % 1000000000) };
	int r = 0;
	window();
	pthread_mutex_lock(&zm);
	sleeping = true; aborted = false;
	while (!aborted && r != ETIMEDOUT) r = pthread_cond_timedwait(&zc, &zm, &a);
	sleeping = false;
	pthread_mutex_unlock(&zm);
	return aborted ? KERN_ABORTED : KERN_SUCCESS;
}
static void thread_suspend(thread_act_t) {}		// (it may go on for a few instructions: the race is the abort's)
static void thread_resume(thread_act_t) {}
static void thread_abort(thread_act_t) { pthread_mutex_lock(&zm); if (sleeping) { aborted = true; pthread_cond_signal(&zc); } else lost++; pthread_mutex_unlock(&zm); }
static thread_act_t mach_thread_self(void) { return pthread_self(); }
enum { QOS_CLASS_USER_INTERACTIVE };
static void pthread_set_qos_class_self_np(int, int) {}
struct mach_timebase_info_data_t { uint32_t numer, denom; };
static void mach_timebase_info(mach_timebase_info_data_t *t) { t->numer = 125; t->denom = 3; }
struct thread_time_constraint_policy_data_t { uint32_t period, computation, constraint; int preemptible; };
typedef int *thread_policy_t;
enum { THREAD_TIME_CONSTRAINT_POLICY, THREAD_TIME_CONSTRAINT_POLICY_COUNT, TRUE = 1 };
static pthread_t pthread_mach_thread_np(pthread_t t) { return t; }
static kern_return_t thread_policy_set(pthread_t, int, thread_policy_t p, int) { return p[1] == 6000 && p[2] == 24000 ? KERN_SUCCESS : KERN_ABORTED; }

// ---- what timer.cpp needs of the emulator
#define PRECISE_TIMING 1
#ifdef LINUX
#include <signal.h>
#include <semaphore.h>
#define PRECISE_TIMING_POSIX 1
#define TIMER_HOST_CLOCK CLOCK_MONOTONIC
typedef struct timespec tm_time_t;
#else
#define PRECISE_TIMING_MACH 1
typedef mach_timespec_t tm_time_t;
#endif
#define SHEEPSHAVER 1
#define D(x)
static uint8 ram[65536];
static uint32 ReadMacInt32(uint32 a) { uint32 v; memcpy(&v, ram + a, 4); return v; }
static uint32 ReadMacInt16(uint32 a) { uint16 v; memcpy(&v, ram + a, 2); return v; }
static void WriteMacInt32(uint32 a, uint32 v) { memcpy(ram + a, &v, 4); }
static void WriteMacInt16(uint32 a, uint32 v) { uint16 w = v; memcpy(ram + a, &w, 2); }
enum { qLink = 0, qType = 4 };
static void timer_current_time(tm_time_t &t) { const uint64 n = now_ns(); t.tv_sec = n / 1000000000; t.tv_nsec = n % 1000000000; }
static void timer_add_time(tm_time_t &r, tm_time_t a, tm_time_t b) { const uint64 n = (a.tv_sec + (uint64)b.tv_sec) * 1000000000 + a.tv_nsec + b.tv_nsec; r.tv_sec = n / 1000000000; r.tv_nsec = n % 1000000000; }
static void timer_sub_time(tm_time_t &r, tm_time_t a, tm_time_t b) { r.tv_sec = a.tv_sec - b.tv_sec; r.tv_nsec = a.tv_nsec - b.tv_nsec; if (r.tv_nsec < 0) { r.tv_sec--; r.tv_nsec += 1000000000; } }
static int timer_cmp_time(tm_time_t a, tm_time_t b) { return a.tv_sec == b.tv_sec ? (int)(a.tv_nsec - b.tv_nsec) : (int)(a.tv_sec - b.tv_sec); }
static void timer_mac2host_time(tm_time_t &r, int32 t) { const uint64 us = t > 0 ? t * 1000ULL : -(int64)t; r.tv_sec = us / 1000000; r.tv_nsec = (us % 1000000) * 1000; }
static int32 timer_host2mac_time(tm_time_t t) { const int64 us = (int)t.tv_sec * 1000000LL + t.tv_nsec / 1000; return us < 0 ? 0 : us > 0x7fffffff ? us / 1000 : -us; }
static volatile uint32 InterruptFlags;
enum { INTFLAG_TIMER = 1 };
static pthread_mutex_t im = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t ic;
static void SetInterruptFlag(uint32 f) { __sync_fetch_and_or(&InterruptFlags, f); }
static void TriggerInterrupt(void) { pthread_mutex_lock(&im); pthread_cond_signal(&ic); pthread_mutex_unlock(&im); }
static void Delay_usec(uint32 us) { usleep(us); }
struct M68kRegisters { uint32 d[8], a[8]; };
static void task_ran(uint32 tm);
static void Execute68k(uint32, M68kRegisters *r) { task_ran(r->a[1]); }
#define printf(...) fprintf(stderr, __VA_ARGS__)
void TimerReset(void);
#define pthread_cond_signal cond_signal_counted
#undef PTHREAD_COND_INITIALIZER
#define PTHREAD_COND_INITIALIZER {}
#include "timer_under_test.cpp"
#undef pthread_cond_signal
#undef printf

// ---- Mac OS: tasks primed again when they run, others installed and removed meanwhile
static int N = 1;
static uint32 seed = 1;
static uint32 rnd(uint32 n) { seed = seed * 1103515245 + 12345; return (seed >> 8) % n; }
static void task_ran(uint32 tm)
{
	if (rnd(4) == 0) { RmvTime(tm); InsTime(tm, 0xa058); }			// as sound and network drivers do
	PrimeTime(tm, -(int32)(200 + rnd(4000)));
}
int main(int argc, char **argv)
{
	const double secs = argc > 1 ? atof(argv[1]) : 10;
	if (argc > 2) window_ns = (uint64)(atof(argv[2]) * 1000);
	if (argc > 3) N = atoi(argv[3]);
	cond_init(&zc); cond_init(&ic);
#if defined(HAS_COND) && !defined(LINUX)
	cond_init(&wakeup_time_cond);			// (on the clock timedwait_relative_np uses here)
#endif
	TimerInit();
	usleep(20000);
	for (int i = 0; i < N; i++) { const uint32 tm = 0x100 + 32 * i; WriteMacInt32(tm + 6, 0x1000); InsTime(tm, 0xa058); PrimeTime(tm, -1000 * (i + 1)); }
	const uint64 end = now_ns() + (uint64)(secs * 1e9);
	uint64 tick = now_ns();
	while (now_ns() < end) {				// the emulator: interrupts, and a tick 60 times a second
		tick += 16667000;
		while (now_ns() < tick) {
			if (__sync_fetch_and_and(&InterruptFlags, ~INTFLAG_TIMER) & INTFLAG_TIMER) { TimerInterrupt(); continue; }
			struct timespec t = { (time_t)(tick / 1000000000), (long)(tick % 1000000000) };
			pthread_mutex_lock(&im);
			if (!(InterruptFlags & INTFLAG_TIMER)) pthread_cond_timedwait(&ic, &im, &t);
			pthread_mutex_unlock(&im);
		}
	}
	printf("%llu tasks run in %.0f s, late by %.0f us on average, at most %.1f ms; %llu more than 1 ms late; thread_abort() found it awake %llu times; woken %llu times\n",
		   (unsigned long long)tm_task_calls, secs, tm_late_sum_us / (double)(tm_task_calls ? tm_task_calls : 1), tm_late_max_us / 1000.0,
		   (unsigned long long)tm_late_over_1ms, (unsigned long long)lost, (unsigned long long)signals);
	// what a call costs: a task far away primed again and again
	const uint64 t0 = now_ns();
	for (int i = 0; i < 20000; i++) PrimeTime(0x100 + 32 * (i % N), 100000 + i % 7);
	printf("PrimeTime: %.2f us\n", (now_ns() - t0) / 20000000.0);
	TimerExit();
	return 0;
}
