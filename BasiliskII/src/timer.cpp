/*
 *  timer.cpp - Time Manager emulation
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer and Marc Hellwig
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
#include "timer.h"
#include "macos_util.h"
#include "main.h"
#include "cpu_emulation.h"

#if PRECISE_TIMING_POSIX
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <errno.h>
#endif

#if PRECISE_TIMING_MACH
#include <mach/mach.h>
#endif

#ifdef __APPLE__
#include <pthread/qos.h>
#endif

#define DEBUG 0
#include "debug.h"


#define TM_QUEUE 0			// Enable TMQueue management (doesn't work)


// Definitions for Time Manager
enum {	// TMTask struct
	tmAddr = 6,
	tmCount = 10,
	tmWakeUp = 14,
	tmReserved = 18
};


// Array of additional info for each installed TMTask
struct TMDesc {
	uint32 task;		// Mac address of associated TMTask
	tm_time_t wakeup;	// Time this task is scheduled for execution
	TMDesc *next;
	bool primed;		// PrimeTime called since InsTime (0.1.62)
	tm_time_t primed_at;	// when PrimeTime was called (r75: lateness for the profile)
};

static TMDesc *tmDescList;

#if PRECISE_TIMING
#if PRECISE_TIMING_BEOS
static thread_id timer_thread = -1;
static bool thread_active = true;
static const tm_time_t wakeup_time_max = 0x7fffffffffffffff; 
static volatile tm_time_t wakeup_time = wakeup_time_max;
static sem_id wakeup_time_sem = -1;
static int32 timer_func(void *arg);
#endif
#if PRECISE_TIMING_POSIX
static pthread_t timer_thread;
static bool timer_thread_active = false;
static volatile bool timer_thread_cancel = false;
static tm_time_t wakeup_time_max = { 0x7fffffff, 999999999 };
static tm_time_t wakeup_time = wakeup_time_max;
static pthread_mutex_t wakeup_time_lock = PTHREAD_MUTEX_INITIALIZER;
static void *timer_func(void *arg);
#endif
#if PRECISE_TIMING_MACH
static clock_serv_t system_clock;
static thread_act_t timer_thread;
static bool timer_thread_active = false;
static tm_time_t wakeup_time_max = { 0x7fffffff, 999999999 };
static tm_time_t wakeup_time = wakeup_time_max;
static semaphore_t wakeup_time_sem;
static void *timer_func(void *arg);
#endif
#if PRECISE_TIMING_WINDOWS
static const tm_time_t wakeup_time_max = 0x7fffffffffffffff;
static bool thread_active = false;
static HANDLE wakeup_event = NULL;
static tm_time_t wakeup_time = wakeup_time_max;
static CRITICAL_SECTION wakeup_time_lock;
static HANDLE timer_thread = NULL;
static DWORD WINAPI timer_func(void *arg);
#endif
#endif


inline static void free_desc(TMDesc *desc)
{
	if (desc == tmDescList) {
		tmDescList = desc->next;
	} else {
		for (TMDesc *d = tmDescList; d; d = d->next) {
			if (d->next == desc) {
				d->next = desc->next;
				break;
			}
		}
	}
	delete desc;
}

/*
 *  Find descriptor associated with given TMTask
 */

inline static TMDesc *find_desc(uint32 tm)
{
	TMDesc *desc = tmDescList;
	while (desc) {
		if (desc->task == tm) {
			return desc;
		}
		desc = desc->next;
	}
	return NULL;
}


/*
 *  Enqueue task in Time Manager queue
 */

static void enqueue_tm(uint32 tm)
{
#if TM_QUEUE
	uint32 tm_var = ReadMacInt32(0xb30);
	WriteMacInt32(tm + qLink, ReadMacInt32(tm_var));
	WriteMacInt32(tm_var, tm);
#endif
}


/*
 *  Remove task from Time Manager queue
 */

static void dequeue_tm(uint32 tm)
{
#if TM_QUEUE
	uint32 p = ReadMacInt32(0xb30);
	while (p) {
		uint32 next = ReadMacInt32(p + qLink);
		if (next == tm) {
			WriteMacInt32(p + qLink, ReadMacInt32(next + qLink));
			return;
		}
	}
#endif
}


/*
 *  Timer thread operations
 */

#if PRECISE_TIMING_POSIX
const int SIGSUSPEND = SIGRTMIN + 6;
const int SIGRESUME  = SIGRTMIN + 7;
static struct sigaction sigsuspend_action;
static struct sigaction sigresume_action;

static int suspend_count = 0;
static pthread_mutex_t suspend_count_lock = PTHREAD_MUTEX_INITIALIZER;
static sem_t suspend_ack_sem;
static sigset_t suspend_handler_mask;

// Signal handler for suspended thread
static void sigsuspend_handler(int sig)
{
	const int saved_errno = errno;		// sigsuspend always sets it (EINTR); the
	sem_post(&suspend_ack_sem);			// interrupted code keeps its own (0.1.51,
	sigsuspend(&suspend_handler_mask);	// found by the thread checker)
	errno = saved_errno;
}

// Signal handler for resumed thread
static void sigresume_handler(int sig)
{
	/* simply trigger a signal to stop clock_nanosleep() */
}

// Initialize timer thread
static bool timer_thread_init(void)
{
	// Install suspend signal handler
	sigemptyset(&sigsuspend_action.sa_mask);
	sigaddset(&sigsuspend_action.sa_mask, SIGRESUME);
	sigsuspend_action.sa_handler = sigsuspend_handler;
	sigsuspend_action.sa_flags = SA_RESTART;
#ifdef HAVE_SIGNAL_SA_RESTORER
	sigsuspend_action.sa_restorer = NULL;
#endif
	if (sigaction(SIGSUSPEND, &sigsuspend_action, NULL) < 0)
		return false;

	// Install resume signal handler
	sigemptyset(&sigresume_action.sa_mask);
	sigresume_action.sa_handler = sigresume_handler;
	sigresume_action.sa_flags = SA_RESTART;
#ifdef HAVE_SIGNAL_SA_RESTORER
	sigresume_action.sa_restorer = NULL;
#endif
	if (sigaction(SIGRESUME, &sigresume_action, NULL) < 0)
		return false;

	// Initialize semaphore
	if (sem_init(&suspend_ack_sem, 0, 0) < 0)
		return false;

	// Initialize suspend_handler_mask, it excludes SIGRESUME
	if (sigfillset(&suspend_handler_mask) != 0)
		return false;
	if (sigdelset(&suspend_handler_mask, SIGRESUME) != 0)
		return false;

	// Create thread in running state
	suspend_count = 0;
	return (pthread_create(&timer_thread, NULL, timer_func, NULL) == 0);
}

// Kill timer thread
static void timer_thread_kill(void)
{
	timer_thread_cancel = true;
#ifdef HAVE_PTHREAD_CANCEL
	pthread_cancel(timer_thread);
#endif
	pthread_join(timer_thread, NULL);
}

// Suspend timer thread
static void timer_thread_suspend(void)
{
	pthread_mutex_lock(&suspend_count_lock);
	if (suspend_count == 0) {
		suspend_count ++;
		if (pthread_kill(timer_thread, SIGSUSPEND) == 0)
			sem_wait(&suspend_ack_sem);
	}
	pthread_mutex_unlock(&suspend_count_lock);
}

// Resume timer thread
static void timer_thread_resume(void)
{
	pthread_mutex_lock(&suspend_count_lock);
	assert(suspend_count > 0);
	if (suspend_count == 1) {
		suspend_count = 0;
		pthread_kill(timer_thread, SIGRESUME);
	}
	pthread_mutex_unlock(&suspend_count_lock);
}
#endif


/*
 *  Initialize Time Manager
 */

void TimerInit(void)
{
	TimerReset();

#if PRECISE_TIMING
	// Start timer thread
#if PRECISE_TIMING_BEOS
	wakeup_time_sem = create_sem(1, "Wakeup Time");
	timer_thread = spawn_thread(timer_func, "Time Manager", B_REAL_TIME_PRIORITY, NULL);
	resume_thread(timer_thread);
#elif PRECISE_TIMING_MACH
	pthread_t pthread;

	host_get_clock_service(mach_host_self(), REALTIME_CLOCK, &system_clock);
	semaphore_create(mach_task_self(), &wakeup_time_sem, SYNC_POLICY_FIFO, 1);

	pthread_create(&pthread, NULL, &timer_func, NULL);
#endif
#if PRECISE_TIMING_POSIX
	timer_thread_active = timer_thread_init();
#endif
#if PRECISE_TIMING_WINDOWS
	InitializeCriticalSection(&wakeup_time_lock);
	thread_active = true;
	wakeup_time = wakeup_time_max;
	wakeup_event = CreateEvent(NULL, TRUE, FALSE, NULL);
	timer_thread = CreateThread(NULL, 0, timer_func, NULL, 0, NULL);
#endif
#endif
}


/*
 *  Exit Time Manager
 */

void TimerExit(void)
{
#if PRECISE_TIMING
	// Quit timer thread
#if PRECISE_TIMING_BEOS
	if (timer_thread > 0) {
		status_t l;
		thread_active = false;
		suspend_thread(timer_thread);
		resume_thread(timer_thread);
		wait_for_thread(timer_thread, &l);
		delete_sem(wakeup_time_sem);
	}
#endif
#if PRECISE_TIMING_MACH
	if (timer_thread > 0) {
		timer_thread_active = false;
		semaphore_destroy(mach_task_self(), wakeup_time_sem);
	}
#endif
#if PRECISE_TIMING_POSIX
	if (timer_thread_active) {
		timer_thread_kill();
	}
#endif
#if PRECISE_TIMING_WINDOWS
	if (timer_thread != NULL) {
		EnterCriticalSection(&wakeup_time_lock);
		thread_active = false;
		LeaveCriticalSection(&wakeup_time_lock);
		SetEvent(wakeup_event);
		WaitForSingleObject(timer_thread, INFINITE);
		CloseHandle(timer_thread);
		CloseHandle(wakeup_event);
		timer_thread = NULL;
		wakeup_event = NULL;
		DeleteCriticalSection(&wakeup_time_lock);
	}
#endif
#endif
}


/*
 *  Emulator reset, remove all timer tasks
 */

void TimerReset(void)
{
	TMDesc *desc = tmDescList;
	while (desc) {
		TMDesc *next = desc->next;
		delete desc;
		desc = next;
	}
	tmDescList = NULL;
}


/*
 *  Insert timer task
 */

int16 InsTime(uint32 tm, uint16 trap)
{
	D(bug("InsTime %08lx, trap %04x\n", tm, trap));
	WriteMacInt16(tm + qType, (ReadMacInt16(tm + qType) & 0x1fff) | ((trap << 4) & 0x6000));
	if (find_desc(tm))
		printf("WARNING: InsTime(%08x): Task re-inserted\n", tm);
	else {
		TMDesc *desc = new TMDesc;
		desc->task = tm;
		desc->primed = false;
		timer_current_time(desc->wakeup);	// never a garbage time (0.1.62)
		desc->primed_at = desc->wakeup;
		desc->next = tmDescList;
		tmDescList = desc;
	}
	return 0;
}


/*
 *  Remove timer task
 */

int16 RmvTime(uint32 tm)
{
	D(bug("RmvTime %08lx\n", tm));

	// Find descriptor
	TMDesc *desc = find_desc(tm);
	if (!desc) {
		printf("WARNING: RmvTime(%08x): Descriptor not found\n", tm);
		return 0;
	}

	// Task active?
#if PRECISE_TIMING_BEOS
	while (acquire_sem(wakeup_time_sem) == B_INTERRUPTED) ;
	suspend_thread(timer_thread);
#endif
#if PRECISE_TIMING_MACH
	semaphore_wait(wakeup_time_sem);
	thread_suspend(timer_thread);
#endif
#if PRECISE_TIMING_POSIX
	pthread_mutex_lock(&wakeup_time_lock);
	timer_thread_suspend();
#endif
#if PRECISE_TIMING_WINDOWS
	EnterCriticalSection(&wakeup_time_lock);
#endif
	if (ReadMacInt16(tm + qType) & 0x8000) {

		// Yes, make task inactive and remove it from the Time Manager queue
		WriteMacInt16(tm + qType, ReadMacInt16(tm + qType) & 0x7fff);
		dequeue_tm(tm);
#if PRECISE_TIMING
		// Look for next task to be called and set wakeup_time
		wakeup_time = wakeup_time_max;
		for (TMDesc *d = tmDescList; d; d = d->next)
			if ((ReadMacInt16(d->task + qType) & 0x8000))
				if (timer_cmp_time(d->wakeup, wakeup_time) < 0)
					wakeup_time = d->wakeup;
#endif

		// Compute remaining time
		tm_time_t remaining, current;
		timer_current_time(current);
		timer_sub_time(remaining, desc->wakeup, current);
		WriteMacInt32(tm + tmCount, timer_host2mac_time(remaining));
	} else
		WriteMacInt32(tm + tmCount, 0);
	D(bug(" tmCount %d\n", ReadMacInt32(tm + tmCount)));
#if PRECISE_TIMING_BEOS
	release_sem(wakeup_time_sem);
	thread_info info;
	do {
		resume_thread(timer_thread);			// This will unblock the thread
		get_thread_info(timer_thread, &info);
	} while (info.state == B_THREAD_SUSPENDED);	// Sometimes, resume_thread() doesn't work (BeOS bug?)
#endif
#if PRECISE_TIMING_MACH
	semaphore_signal(wakeup_time_sem);
	thread_abort(timer_thread);
	thread_resume(timer_thread);
#endif
#if PRECISE_TIMING_POSIX
	pthread_mutex_unlock(&wakeup_time_lock);
	timer_thread_resume();
	assert(suspend_count == 0);
#endif
#if PRECISE_TIMING_WINDOWS
	LeaveCriticalSection(&wakeup_time_lock);
	SetEvent(wakeup_event);
#endif

	// Free descriptor
	free_desc(desc);
	return 0;
}


/*
 *  Start timer task
 */

int16 PrimeTime(uint32 tm, int32 time)
{
	D(bug("PrimeTime %08x, time %d\n", tm, time));

	// Find descriptor
	TMDesc *desc = find_desc(tm);
	if (!desc) {
		printf("FATAL: PrimeTime(%08x): Descriptor not found\n", tm);
		return 0;
	}

	// Convert delay time
	tm_time_t delay;
	timer_mac2host_time(delay, time);

	timer_current_time(desc->primed_at);

	// Extended task?
	if (ReadMacInt16(tm + qType) & 0x4000) {

		// Yes, tmWakeUp set and primed since InsXTime: relative to the last
		// scheduled time (no drift)
		if (ReadMacInt32(tm + tmWakeUp) && desc->primed) {
			tm_time_t wakeup;
			timer_add_time(wakeup, desc->wakeup, delay);
			desc->wakeup = wakeup;

		} else if (ReadMacInt32(tm + tmWakeUp)) {

			// First PrimeTime after InsXTime with tmWakeUp still set: a task
			// stopped by RmvTime and installed again. PrimeTime(0) continues
			// its delay: the time RmvTime left in tmCount (a long: -us, or ms),
			// from now. The new descriptor has no last scheduled time: from
			// now too, never from an old one (0.1.62; the G4 resumes a 100 ms
			// task stopped after 30 ms about 70 ms later: GaiaVoyage probe
			// 0.19, 15 Dec; 0.1.58 to 0.1.61 started it at once)
			if (time == 0)
				timer_mac2host_time(delay, (int32)ReadMacInt32(tm + tmCount));
			tm_time_t now;
			timer_current_time(now);
			timer_add_time(desc->wakeup, now, delay);

		} else {

			// No, calculate wakeup time relative to current time
			tm_time_t now;
			timer_current_time(now);
			timer_add_time(desc->wakeup, now, delay);
		}

		// Set tmWakeUp to indicate that task was scheduled
		WriteMacInt32(tm + tmWakeUp, 0x12345678);
		desc->primed = true;

	} else {

		// Not extended task, calculate wakeup time relative to current time
		tm_time_t now;
		timer_current_time(now);
		timer_add_time(desc->wakeup, now, delay);
	}

	// Make task active and enqueue it in the Time Manager queue
#if PRECISE_TIMING_BEOS
	while (acquire_sem(wakeup_time_sem) == B_INTERRUPTED) ;
	suspend_thread(timer_thread);
#endif
#if PRECISE_TIMING_MACH
	semaphore_wait(wakeup_time_sem);
	thread_suspend(timer_thread);
#endif
#if PRECISE_TIMING_POSIX
	pthread_mutex_lock(&wakeup_time_lock);
	timer_thread_suspend();
#endif
#if PRECISE_TIMING_WINDOWS
	EnterCriticalSection(&wakeup_time_lock);
#endif
	WriteMacInt16(tm + qType, ReadMacInt16(tm + qType) | 0x8000);
	enqueue_tm(tm);
#if PRECISE_TIMING
	// Look for next task to be called and set wakeup_time
	wakeup_time = wakeup_time_max;
	for (TMDesc *d = tmDescList; d; d = d->next)
		if ((ReadMacInt16(d->task + qType) & 0x8000))
			if (timer_cmp_time(d->wakeup, wakeup_time) < 0)
				wakeup_time = d->wakeup;
#if PRECISE_TIMING_BEOS
	release_sem(wakeup_time_sem);
	thread_info info;
	do {
		resume_thread(timer_thread);			// This will unblock the thread
		get_thread_info(timer_thread, &info);
	} while (info.state == B_THREAD_SUSPENDED);	// Sometimes, resume_thread() doesn't work (BeOS bug?)
#endif
#if PRECISE_TIMING_MACH
	semaphore_signal(wakeup_time_sem);
	thread_abort(timer_thread);
	thread_resume(timer_thread);
#endif
#if PRECISE_TIMING_POSIX
	pthread_mutex_unlock(&wakeup_time_lock);
	timer_thread_resume();
	assert(suspend_count == 0);
#endif
#if PRECISE_TIMING_WINDOWS
	LeaveCriticalSection(&wakeup_time_lock);
	SetEvent(wakeup_event);
#endif
#endif
	return 0;
}


/*
 *  Time Manager thread
 */

#if PRECISE_TIMING
/*
 *  SheepShaver drops an interrupt that comes while Mac OS is in one
 *  (handle_interrupt: XLM_IRQ_NEST). A task due then (the next one of a
 *  1 ms task behind schedule, or due while the 60 Hz work runs) waited for
 *  the next tick, up to 16 ms: GaiaVoyage's probe 0.19 saw an InsXTime task
 *  of 1 ms run every 2.06 ms on the Mac Pro, its lateness growing to 15 s
 *  (the G4: every 1.000 ms). Triggered again until Mac OS takes it, as the
 *  tick thread waits (0.1.44); 20 ms at most, then the next tick takes it
 *  (0.1.62). Basilisk II's 68k keeps a masked interrupt pending: nothing to do
 */
static void timer_trigger_until_taken(void)
{
#ifdef SHEEPSHAVER
	for (int w = 0; w < 120 && (InterruptFlags & INTFLAG_TIMER); w++) {
		Delay_usec(w < 20 ? 50 : 200);
		if (InterruptFlags & INTFLAG_TIMER)
			TriggerInterrupt();
	}
#endif
}
#endif

#if PRECISE_TIMING_BEOS
static int32 timer_func(void *arg)
{
	while (thread_active) {

		// Wait until time specified by wakeup_time
		snooze_until(wakeup_time, B_SYSTEM_TIMEBASE);

		while (acquire_sem(wakeup_time_sem) == B_INTERRUPTED) ;
		if (wakeup_time < system_time()) {

			// Timer expired, trigger interrupt
			wakeup_time = wakeup_time_max;
			SetInterruptFlag(INTFLAG_TIMER);
			TriggerInterrupt();
		}
		release_sem(wakeup_time_sem);
	}
	return 0;
}
#endif

#if PRECISE_TIMING_MACH
/*
 *  0.1.59: interactive QoS = no timer coalescing. At the default QoS macOS
 *  stretched this thread's waits: Time Manager tasks ran 1.2-3.3 ms late on
 *  the Intel mini (profiles of 14 Dec), 0.1 ms on Linux. It only sleeps
 *  until the next task, so no wake-up is added.
 */
static void *timer_func(void *arg)
{
	pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
	timer_thread = mach_thread_self();
	timer_thread_active = true;

	while (timer_thread_active) {
		clock_sleep(system_clock, TIME_ABSOLUTE, wakeup_time, NULL);
		semaphore_wait(wakeup_time_sem);

		tm_time_t system_time;

		timer_current_time(system_time);
		bool fired = false;
		if (timer_cmp_time(wakeup_time, system_time) < 0) {
			wakeup_time = wakeup_time_max;
			SetInterruptFlag(INTFLAG_TIMER);
			TriggerInterrupt();
			fired = true;
		}
		semaphore_signal(wakeup_time_sem);
		if (fired)
			timer_trigger_until_taken();
	}
	return NULL;
}
#endif

#if PRECISE_TIMING_POSIX
static void *timer_func(void *arg)
{
	while (!timer_thread_cancel) {
		// Wait until time specified by wakeup_time
		clock_nanosleep(TIMER_HOST_CLOCK, TIMER_ABSTIME, &wakeup_time, NULL);

		tm_time_t system_time;
		timer_current_time(system_time);
		if (timer_cmp_time(wakeup_time, system_time) < 0) {

			// Timer expired, trigger interrupt
			pthread_mutex_lock(&wakeup_time_lock);
			wakeup_time = wakeup_time_max;
			pthread_mutex_unlock(&wakeup_time_lock);
			SetInterruptFlag(INTFLAG_TIMER);
			TriggerInterrupt();
			timer_trigger_until_taken();
		}
	}
	return NULL;
}
#endif

#if PRECISE_TIMING_WINDOWS
static HANDLE create_waitable_timer(void)
{
	// The manual-reset and high-resolution flags are 0x1 and 0x2 respectively.
	// High resolution is supported from Windows 10 version 1803. Windows XP
	// does not export CreateWaitableTimerExW, so resolve it at runtime and use
	// the normal timer when the API or high-resolution flag is unavailable.
	typedef HANDLE (WINAPI *create_waitable_timer_ex_w_proc)(
		LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
	const DWORD manual_reset = 0x1;
	const DWORD high_resolution = 0x2;
	HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
	if (kernel32 != NULL) {
		create_waitable_timer_ex_w_proc create_ex =
			(create_waitable_timer_ex_w_proc)GetProcAddress(kernel32, "CreateWaitableTimerExW");
		if (create_ex != NULL) {
			HANDLE timer = create_ex(NULL, NULL,
				manual_reset | high_resolution, TIMER_ALL_ACCESS);
			if (timer != NULL)
				return timer;
		}
	}
	return CreateWaitableTimer(NULL, TRUE, NULL);
}

static DWORD WINAPI timer_func(void *arg)
{
	HANDLE timer = create_waitable_timer();
	HANDLE wakeups[2] = {timer, wakeup_event};

	if (timer == NULL)
		return 0;

	for (;;) {
		EnterCriticalSection(&wakeup_time_lock);
		if (!thread_active) {
			LeaveCriticalSection(&wakeup_time_lock);
			break;
		}

		ResetEvent(wakeup_event);
		tm_time_t next_wakeup = wakeup_time;
		LeaveCriticalSection(&wakeup_time_lock);

		tm_time_t now;
		timer_current_time(now);
		if (timer_cmp_time(next_wakeup, now) <= 0) {
			bool trigger = false;
			EnterCriticalSection(&wakeup_time_lock);
			if (thread_active && timer_cmp_time(wakeup_time, now) <= 0) {
				wakeup_time = wakeup_time_max;
				trigger = true;
			}
			LeaveCriticalSection(&wakeup_time_lock);
			if (trigger) {
				SetInterruptFlag(INTFLAG_TIMER);
				TriggerInterrupt();
				timer_trigger_until_taken();
			}
			continue;
		}

		LARGE_INTEGER due_time;
		due_time.QuadPart = -(next_wakeup - now);
		if (!SetWaitableTimer(timer, &due_time, 0, NULL, NULL, FALSE))
			break;
		if (WaitForMultipleObjects(2, wakeups, FALSE, INFINITE) == WAIT_FAILED)
			break;
	}

	CloseHandle(timer);
	return 0;
}
#endif


/*
 *  Timer interrupt function (executed as part of 60Hz interrupt)
 */

// How late tasks ran after their wake-up time, for SheepShaver's profiler
// (0.1.58): timer thread wake-up + interrupt delivery + Mac OS's masking
uint64 tm_task_calls, tm_late_sum_us, tm_late_max_us, tm_late_over_1ms;

void TimerInterrupt(void)
{
	// Look for active TMTasks that have expired
	tm_time_t now;
	timer_current_time(now);
	TMDesc *desc = tmDescList;
	while (desc) {
		TMDesc *next = desc->next;
		uint32 tm = desc->task;
		if ((ReadMacInt16(tm + qType) & 0x8000) && timer_cmp_time(desc->wakeup, now) <= 0) {

			// Found one, mark as inactive and remove it from the Time Manager queue
			WriteMacInt16(tm + qType, ReadMacInt16(tm + qType) & 0x7fff);
			dequeue_tm(tm);

			// Call timer function
			uint32 addr = ReadMacInt32(tm + tmAddr);
			if (addr) {
				// Late from the wake-up time, or from the PrimeTime call when a
				// drift-free task was primed after its time had passed (it runs
				// at once, as on a real Mac): not late then (r75; before, a task
				// primed again after a long rest counted that rest as late)
				tm_time_t late, from = desc->wakeup;
				if (timer_cmp_time(desc->primed_at, from) > 0)
					from = desc->primed_at;
				timer_sub_time(late, now, from);
				const int32 m = timer_host2mac_time(late);	// -us, or ms when long
				const uint64 us = m < 0 ? (uint64)(-(int64)m) : (uint64)m * 1000;
				tm_task_calls++;
				tm_late_sum_us += us;
				if (us > tm_late_max_us)
					tm_late_max_us = us;
				if (us > 1000)
					tm_late_over_1ms++;
				D(bug("Calling TimeTask %08lx, addr %08lx\n", tm, addr));
				M68kRegisters r;
				r.a[0] = addr;
				r.a[1] = tm;
				Execute68k(r.a[0], &r);
				D(bug(" returned from TimeTask\n"));
			}
		}
		desc = next;
	}

#if PRECISE_TIMING
	// Look for next task to be called and set wakeup_time
#if PRECISE_TIMING_BEOS
	while (acquire_sem(wakeup_time_sem) == B_INTERRUPTED) ;
	suspend_thread(timer_thread);
#endif
#if PRECISE_TIMING_MACH
	semaphore_wait(wakeup_time_sem);
	thread_suspend(timer_thread);
#endif
#if PRECISE_TIMING_POSIX
	pthread_mutex_lock(&wakeup_time_lock);
	timer_thread_suspend();
#endif
#if PRECISE_TIMING_WINDOWS
	EnterCriticalSection(&wakeup_time_lock);
#endif
	wakeup_time = wakeup_time_max;
	for (TMDesc *d = tmDescList; d; d = d->next)
		if ((ReadMacInt16(d->task + qType) & 0x8000))
			if (timer_cmp_time(d->wakeup, wakeup_time) < 0)
				wakeup_time = d->wakeup;
#if PRECISE_TIMING_BEOS
	release_sem(wakeup_time_sem);
	thread_info info;
	do {
		resume_thread(timer_thread);			// This will unblock the thread
		get_thread_info(timer_thread, &info);
	} while (info.state == B_THREAD_SUSPENDED);	// Sometimes, resume_thread() doesn't work (BeOS bug?)
#endif
#if PRECISE_TIMING_MACH
	semaphore_signal(wakeup_time_sem);
	thread_abort(timer_thread);
	thread_resume(timer_thread);
#endif
#if PRECISE_TIMING_POSIX
	pthread_mutex_unlock(&wakeup_time_lock);
	timer_thread_resume();
	assert(suspend_count == 0);
#endif
#if PRECISE_TIMING_WINDOWS
	LeaveCriticalSection(&wakeup_time_lock);
	SetEvent(wakeup_event);
#endif
#endif
}
