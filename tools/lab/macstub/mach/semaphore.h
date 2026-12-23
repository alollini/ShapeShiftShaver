#pragma once
#include <mach/mach.h>
typedef mach_port_t semaphore_t;
#define SYNC_POLICY_FIFO 0
extern "C" { kern_return_t semaphore_create(task_t, semaphore_t *, int, int); kern_return_t semaphore_destroy(task_t, semaphore_t); kern_return_t semaphore_signal(semaphore_t); kern_return_t semaphore_signal_all(semaphore_t); kern_return_t semaphore_wait(semaphore_t); kern_return_t semaphore_timedwait(semaphore_t, mach_timespec_t); }
#define KERN_OPERATION_TIMED_OUT 49
