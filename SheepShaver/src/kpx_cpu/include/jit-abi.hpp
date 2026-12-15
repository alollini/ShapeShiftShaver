/*
 *  jit-abi.hpp - calling convention of the C functions compiled code calls
 *
 *  ShapeShiftShaver (C) 2026 alollini, GPL v2 (see basic-dyngen.cpp).
 *
 *  The precompiled x86-64 ops are System V code (built on Linux). On 64-bit
 *  Windows, whose C functions use the Microsoft convention, every function
 *  compiled code calls is declared JIT_ABI (System V), and member functions
 *  go through a small System V -> Microsoft stub (nvmemfun.hpp). Elsewhere
 *  JIT_ABI is nothing. (0.1.64, Windows JIT)
 */

#ifndef JIT_ABI_H
#define JIT_ABI_H

#if defined(_WIN64)
#define JIT_ABI __attribute__((sysv_abi))
#else
#define JIT_ABI
#endif

#endif /* JIT_ABI_H */
