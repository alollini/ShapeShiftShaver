#pragma once
#include <stdint.h>
typedef struct dispatch_queue_s *dispatch_queue_t; typedef struct dispatch_semaphore_s *dispatch_semaphore_t; typedef uint64_t dispatch_time_t; typedef void (*dispatch_function_t)(void *);
#define DISPATCH_TIME_NOW 0ull
#define DISPATCH_TIME_FOREVER (~0ull)
#define NSEC_PER_SEC 1000000000ull
extern "C" { dispatch_queue_t dispatch_queue_create(const char *, void *); void dispatch_async_f(dispatch_queue_t, void *, dispatch_function_t); void dispatch_sync_f(dispatch_queue_t, void *, dispatch_function_t); void dispatch_release(void *); dispatch_semaphore_t dispatch_semaphore_create(long); long dispatch_semaphore_wait(dispatch_semaphore_t, dispatch_time_t); long dispatch_semaphore_signal(dispatch_semaphore_t); dispatch_time_t dispatch_time(dispatch_time_t, int64_t); }
typedef void (^dispatch_block_t)(void);
extern "C" { void dispatch_async(dispatch_queue_t, dispatch_block_t); void dispatch_sync(dispatch_queue_t, dispatch_block_t); }
