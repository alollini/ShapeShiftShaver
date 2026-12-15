/*
 *  test_flags.cpp - flags shared between threads (0.1.50)
 *
 *  The emulator thread sets and clears its CPU's special flags (spcflags:
 *  EXEC_RETURN at the end of every nested run, TRIGGER/HANDLE_INTERRUPT)
 *  while other threads (clock tick, network, sound) set TRIGGER_INTERRUPT.
 *  Up to 0.1.49 the spin lock guarding them did nothing on arm64 (no
 *  testandset for it in Unix/sysdeps.h), so one thread could undo the
 *  other's change: a lost EXEC_RETURN runs past the end of a nested run, a
 *  revived one ends the emulator's main loop ("main loop returned").
 *
 *  Part 1 runs the emulator's pattern against a thread that keeps setting
 *  TRIGGER_INTERRUPT; part 2 counts under one spin lock from two threads.
 *  Prints the counts; exit 1 if any update was lost.
 *  Usage: test_flags [iterations]   (default 5,000,000)
 */

#include "sysdeps.h"
#include "cpu/spcflags.hpp"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static basic_spcflags F;
static volatile int stop_flag = 0;

// The emulator reaches these through calls the compiler cannot see into
// (compiled code, instruction handlers): kept out of line here too, so the
// test measures the threads, not the compiler keeping a copy in a register.
__attribute__((noinline)) static void exec_return_op(void)
{
	F.set(SPCFLAG_CPU_EXEC_RETURN);
}
__attribute__((noinline)) static bool flag_seen(uint32 f)
{
	return F.test(f);
}
__attribute__((noinline)) static void flag_clear(uint32 f)
{
	F.clear(f);
}

// Clock tick / network thread: TriggerInterrupt() as fast as it can
__attribute__((noinline)) static void trigger_interrupt(void)
{
	F.set(SPCFLAG_CPU_TRIGGER_INTERRUPT);
}
static void *setter(void *)
{
	while (!stop_flag)
		trigger_interrupt();
	return NULL;
}

static spinlock_t L = SPIN_LOCK_UNLOCKED;
static long counter = 0;		// plain on purpose: only the lock may order it

__attribute__((noinline)) static void count_one(void)
{
	spin_lock(&L);
	counter++;
	spin_unlock(&L);
}
static void *count_thread(void *arg)
{
	long n = (long)(intptr_t)arg;
	for (long i = 0; i < n; i++)
		count_one();
	return NULL;
}

int main(int argc, char **argv)
{
	long n = argc > 1 ? atol(argv[1]) : 5000000;
	int bad = 0;

	// Part 1: the emulator thread's own flag against another thread's
	pthread_t t;
	pthread_create(&t, NULL, setter, NULL);
	long lost_set = 0, revived = 0, triggers = 0;
	for (long i = 0; i < n; i++) {
		exec_return_op();						// EXEC_RETURN instruction
		if (!flag_seen(SPCFLAG_CPU_EXEC_RETURN))
			lost_set++;
		flag_clear(SPCFLAG_CPU_EXEC_RETURN);	// check_spcflags()
		if (flag_seen(SPCFLAG_CPU_EXEC_RETURN))
			revived++;
		if (flag_seen(SPCFLAG_CPU_TRIGGER_INTERRUPT)) {
			flag_clear(SPCFLAG_CPU_TRIGGER_INTERRUPT);
			triggers++;
		}
	}
	stop_flag = 1;
	pthread_join(t, NULL);
	printf("spcflags: %ld runs, %ld interrupts seen; EXEC_RETURN lost %ld, revived %ld\n",
	       n, triggers, lost_set, revived);
	if (lost_set || revived)
		bad = 1;
	if (triggers == 0) {
		printf("spcflags: the other thread never got in (no contention tested)\n");
		bad = 1;
	}

	// Part 2: one spin lock, two threads
	long m = n / 2;
	pthread_t a, b;
	pthread_create(&a, NULL, count_thread, (void *)m);
	pthread_create(&b, NULL, count_thread, (void *)m);
	pthread_join(a, NULL);
	pthread_join(b, NULL);
	printf("spin lock: %ld of %ld counts kept\n", counter, 2 * m);
	if (counter != 2 * m)
		bad = 1;

	printf(bad ? "test_flags: FAILED (updates lost between threads)\n" : "test_flags: OK\n");
	return bad;
}
