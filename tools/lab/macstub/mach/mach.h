#pragma once
#include <stdint.h>
#include <stddef.h>
#define _STRUCT_ARM_THREAD_STATE64 struct __darwin_arm_thread_state64
#define _STRUCT_X86_THREAD_STATE64 struct __darwin_x86_thread_state64
#define __DARWIN_UNIX03 1
#undef __CONCAT
#define __CONCAT(x,y) x ## y
typedef unsigned int mach_port_t, natural_t, boolean_t, mach_msg_type_number_t, exception_mask_t, mach_msg_size_t, mach_msg_bits_t, mach_msg_option_t, mach_msg_timeout_t, mach_port_right_t, mach_msg_type_name_t;
typedef int kern_return_t, exception_type_t, exception_behavior_t, thread_state_flavor_t, mach_msg_return_t, mach_msg_id_t;
typedef mach_port_t exception_handler_t, thread_t, thread_act_t, mach_port_name_t, task_t, ipc_space_t;
typedef natural_t *thread_state_t; typedef natural_t thread_state_data_t[1296];
typedef int integer_t; typedef integer_t exception_data_type_t; typedef exception_data_type_t *exception_data_t;
typedef int64_t mach_exception_data_type_t; typedef mach_exception_data_type_t *mach_exception_data_t;
typedef struct { mach_msg_bits_t msgh_bits; mach_msg_size_t msgh_size; mach_port_t msgh_remote_port, msgh_local_port, msgh_voucher_port; mach_msg_id_t msgh_id; } mach_msg_header_t;
struct __darwin_arm_thread_state64 { uint64_t __x[29], __fp, __lr, __sp, __pc; uint32_t __cpsr, __pad; };
struct __darwin_x86_thread_state64 { uint64_t __rax, __rbx, __rcx, __rdx, __rdi, __rsi, __rbp, __rsp, __r8, __r9, __r10, __r11, __r12, __r13, __r14, __r15, __rip, __rflags, __cs, __fs, __gs; };
typedef struct __darwin_arm_thread_state64 arm_thread_state64_t; typedef struct __darwin_x86_thread_state64 x86_thread_state64_t;
typedef struct { uint64_t __far; uint32_t __esr, __exception; } arm_exception_state64_t;
typedef struct { uint16_t __trapno, __cpu; uint32_t __err; uint64_t __faultvaddr; } x86_exception_state64_t;
#define ARM_EXCEPTION_STATE64 7
#define ARM_EXCEPTION_STATE64_COUNT 4
#define ARM_THREAD_STATE64 6
#define ARM_THREAD_STATE64_COUNT 68
#define x86_EXCEPTION_STATE64 6
#define x86_EXCEPTION_STATE64_COUNT 4
#define x86_THREAD_STATE64 4
#define x86_THREAD_STATE64_COUNT 42
#define VALID_THREAD_STATE_FLAVOR(x) (x)
#define MACH_PORT_NULL 0
#define KERN_SUCCESS 0
#define KERN_FAILURE 5
#define KERN_INVALID_ADDRESS 1
#define KERN_PROTECTION_FAILURE 2
#define EXC_BAD_ACCESS 1
#define EXC_MASK_BAD_ACCESS 2
#define EXCEPTION_DEFAULT 1
#define EXCEPTION_STATE 2
#define EXCEPTION_STATE_IDENTITY 3
#define MACH_EXCEPTION_CODES 0x80000000
#define THREAD_STATE_MAX 1296
#define MACH_PORT_RIGHT_RECEIVE 1
#define MACH_MSG_TYPE_MAKE_SEND 20
#define MACH_RCV_MSG 2
#define MACH_SEND_MSG 1
#define MACH_MSG_TIMEOUT_NONE 0
#define MACH_MSG_SUCCESS 0
extern "C" { mach_port_t mach_task_self(void), mach_thread_self(void);
kern_return_t thread_get_state(thread_t, thread_state_flavor_t, thread_state_t, mach_msg_type_number_t *);
kern_return_t thread_set_state(thread_t, thread_state_flavor_t, thread_state_t, mach_msg_type_number_t);
kern_return_t mach_port_allocate(ipc_space_t, mach_port_right_t, mach_port_name_t *);
kern_return_t mach_port_deallocate(ipc_space_t, mach_port_name_t);
kern_return_t mach_port_insert_right(ipc_space_t, mach_port_name_t, mach_port_t, mach_msg_type_name_t);
kern_return_t thread_get_exception_ports(thread_t, exception_mask_t, exception_mask_t *, mach_msg_type_number_t *, exception_handler_t *, exception_behavior_t *, thread_state_flavor_t *);
kern_return_t thread_set_exception_ports(thread_t, exception_mask_t, mach_port_t, exception_behavior_t, thread_state_flavor_t);
mach_msg_return_t mach_msg(mach_msg_header_t *, mach_msg_option_t, mach_msg_size_t, mach_msg_size_t, mach_port_name_t, mach_msg_timeout_t, mach_port_name_t); }
typedef unsigned long vm_address_t, vm_size_t; typedef int clock_res_t; typedef struct { unsigned tv_sec; int tv_nsec; } mach_timespec_t;
#ifndef MACH_STUB_MORE
#define MACH_STUB_MORE
typedef mach_port_t clock_serv_t, host_t; typedef int clock_id_t;
#define SYSTEM_CLOCK 0
#define REALTIME_CLOCK 0
#define TIME_ABSOLUTE 0
#define TIME_RELATIVE 1
#define VM_PROT_READ 1
#define VM_PROT_WRITE 2
#define VM_PROT_EXECUTE 4
#define VM_PROT_NONE 0
#define VM_FLAGS_FIXED 0
#define VM_FLAGS_OVERWRITE 0x4000
#define CALENDAR_CLOCK 1
#define MACH_PORT_DEAD (~0u)
extern "C" { kern_return_t clock_sleep(clock_serv_t, int, mach_timespec_t, mach_timespec_t *); mach_port_t mach_host_self(void); kern_return_t host_get_clock_service(host_t, clock_id_t, clock_serv_t *); kern_return_t clock_get_time(clock_serv_t, mach_timespec_t *); }
#include <mach/semaphore.h>
#endif
#ifndef MACH_STUB_TASK
#define MACH_STUB_TASK
 typedef integer_t *task_info_t, *thread_info_t; typedef struct { int seconds, microseconds; } time_value_t;
typedef struct { uint64_t virtual_size, resident_size, resident_size_max; time_value_t user_time, system_time; int policy, suspend_count; } mach_task_basic_info_data_t;
typedef struct { time_value_t user_time, system_time; int cpu_usage, policy, run_state, flags, suspend_count, sleep_time; } thread_basic_info_data_t;
#define MACH_TASK_BASIC_INFO 20
#define MACH_TASK_BASIC_INFO_COUNT 12
#define THREAD_BASIC_INFO 3
#define THREAD_BASIC_INFO_COUNT 10
#include <pthread.h>
extern "C" { kern_return_t thread_suspend(thread_t); kern_return_t thread_resume(thread_t); kern_return_t thread_abort(thread_t); mach_port_t current_task(void); mach_port_t pthread_mach_thread_np(pthread_t); kern_return_t task_info(task_t, int, task_info_t, mach_msg_type_number_t *); kern_return_t thread_info(thread_t, int, thread_info_t, mach_msg_type_number_t *); }
#endif
#ifndef MACH_STUB_VM
#define MACH_STUB_VM
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define KERN_NO_SPACE 3
#define KERN_RESOURCE_SHORTAGE 6
#define EXC_MASK_ARITHMETIC 8
#define MACHINE_THREAD_STATE 1
extern "C" { kern_return_t vm_allocate(mach_port_t, vm_address_t *, vm_size_t, int); kern_return_t vm_deallocate(mach_port_t, vm_address_t, vm_size_t); kern_return_t task_set_exception_ports(task_t, exception_mask_t, mach_port_t, exception_behavior_t, thread_state_flavor_t); }
extern "C++" kern_return_t vm_protect(mach_port_t, vm_address_t, vm_size_t, boolean_t, int);
#endif
#ifndef STUB_THREAD_POLICY
#define STUB_THREAD_POLICY
typedef int *thread_policy_t; typedef struct { uint32_t period, computation, constraint; int preemptible; } thread_time_constraint_policy_data_t;
#define THREAD_TIME_CONSTRAINT_POLICY 2
#define THREAD_TIME_CONSTRAINT_POLICY_COUNT 4
extern "C" { kern_return_t thread_policy_set(thread_t, unsigned, thread_policy_t, mach_msg_type_number_t); }
#endif
