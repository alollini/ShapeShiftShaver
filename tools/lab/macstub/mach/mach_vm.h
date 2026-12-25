#pragma once
#include <mach/mach.h>
typedef uint64_t mach_vm_address_t, mach_vm_offset_t, mach_vm_size_t; typedef int vm_prot_t; typedef unsigned vm_inherit_t;
#define VM_INHERIT_DEFAULT ((vm_inherit_t)1)
extern "C" { kern_return_t mach_vm_allocate(mach_port_t, mach_vm_address_t *, mach_vm_size_t, int); kern_return_t mach_vm_protect(mach_port_t, mach_vm_address_t, mach_vm_size_t, boolean_t, vm_prot_t);
kern_return_t mach_vm_remap(mach_port_t, mach_vm_address_t *, mach_vm_size_t, mach_vm_offset_t, int, mach_port_t, mach_vm_address_t, boolean_t, vm_prot_t *, vm_prot_t *, vm_inherit_t); }
