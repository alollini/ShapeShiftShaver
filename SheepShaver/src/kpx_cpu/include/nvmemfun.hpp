/*
 *  nvmemfun.hpp - Non-virtual member function wrappers
 *
 *  Kheperix (C) 2003 Gwenole Beauchesne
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

#ifndef NVMEMFUN_H
#define NVMEMFUN_H

#include <functional>
#include "jit-abi.hpp"

template <class Arg, class Result>
struct nv_unary_function {
	typedef Arg argument_type;
	typedef Result result_type;
};

template <class Arg1, class Arg2, class Result>
struct nv_binary_function {
	typedef Arg1 first_argument_type;
	typedef Arg2 second_argument_type;
	typedef Result result_type;
};

#ifdef __MINGW32__
#include "vm_alloc.h"
#endif

#if defined __GNUC__
#define HAVE_FAST_NV_MEM_FUN 1
#define MEM_FUN_WORDS  2
#if defined __GXX_ABI_VERSION /* GCC >= 3.0 */
#define MEM_FUN_OFFSET 0
#else
#define MEM_FUN_OFFSET 1
#endif
#endif

#if defined __ICC
#define HAVE_FAST_NV_MEM_FUN 1
#define MEM_FUN_WORDS  2
#define MEM_FUN_OFFSET 0 /* GNU C++ ABI v3 */
#endif

#if defined __EDG__  && defined __sgi
#define HAVE_FAST_NV_MEM_FUN 1
#define MEM_FUN_WORDS  3
#define MEM_FUN_OFFSET 2
#endif

#if HAVE_FAST_NV_MEM_FUN

#if defined(__MINGW32__) && !defined(__aarch64__) && !defined(_M_ARM64)
#define PF_CONVENTION __thiscall
#else
// TODO set a calling convention on other platforms/compilers where the default cc does not pass obj as first param
#define PF_CONVENTION
#endif

template< class PMF, class PF >
inline PF nv_mem_fun_of(PMF pmf) {
    /** Convert member function pointer to a regular function pointer that takes the object as first parameter
    */
	if (pmf == 0)
		return 0;
	union { PMF pmf; uintptr p[MEM_FUN_WORDS]; } x;
	x.pmf = pmf;
	return (PF)x.p[MEM_FUN_OFFSET];
}

template< class R, class T >
class nv_mem_fun_t : public nv_unary_function<T, R> {
	typedef R (T::*pmf_t)();
	typedef R (* PF_CONVENTION pf_t)(T *);
	pf_t pf;
public:
	nv_mem_fun_t(pmf_t pmf) : pf(nv_mem_fun_of<pmf_t, pf_t>(pmf)) {}
	R operator()(T *p) const { return (*pf)(p); }
	pf_t ptr() const { return pf; }
	pf_t default_call_conv_ptr() const { return pf; }
};

template< class R, class T >
class const_nv_mem_fun_t : public nv_unary_function<T, R> {
	typedef R (T::*pmf_t)();
	typedef R (* PF_CONVENTION pf_t)(T *);
	pf_t const pf;
public:
	const_nv_mem_fun_t(pmf_t const pmf) : pf(nv_mem_fun_of<pmf_t, pf_t>(pmf)) {}
	R operator()(const T *p) const { return (*pf)(p); }
	pf_t ptr() const { return pf; }
	pf_t default_call_conv_ptr() const { return pf; }
};

template< class R, class T, class A >
class nv_mem_fun1_t : public nv_binary_function<T, A, R> {
	typedef R (T::*pmf_t)(A);
	typedef R (* PF_CONVENTION pf_t)(T *, A x);
#if defined(__MINGW32__) && !defined(__aarch64__) && !defined(_M_ARM64)
	typedef R (JIT_ABI * default_call_conv_pf_t)(T *, A x);
#endif
	pf_t pf;
public:
	nv_mem_fun1_t(pmf_t pmf) : pf(nv_mem_fun_of<pmf_t, pf_t>(pmf)) {
	#if defined(__MINGW32__) && !defined(__aarch64__) && !defined(_M_ARM64)
		init_func();				
	#endif
	}
	R operator()(T *p, A x) const { return (*pf)(p, x); }
	
	#if defined(__MINGW64__) && !defined(__aarch64__) && !defined(_M_ARM64)

	// 64-bit Windows JIT (0.1.64): compiled code calls with the System V
	// convention (cpu in rdi, opcode in rsi), pf takes the Microsoft one
	// (rcx, rdx, 32 bytes of shadow space). A 27-byte stub per handler,
	// in shared executable pages: rsi, rdi, rbx, rbp, r12-r15 and xmm6-15
	// are kept by pf itself (callee-saved for Microsoft), so the stub only
	// moves the arguments and keeps the stack 16-byte aligned.
private:
	unsigned char * do_convention_call_instance_copy;
	void init_func() {
		static unsigned char *pool;
		static int used = 0;
		const int size = 32, pool_size = 64 * 1024;
		do_convention_call_instance_copy = NULL;
		if (!pf) return;
		if (!pool || used + size > pool_size) {
			pool = (unsigned char *)VirtualAlloc(NULL, pool_size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
			used = 0;
			if (!pool) return;
		}
		unsigned char *p = pool + used;
		used += size;
		static const unsigned char head[] = {
			0x48, 0x89, 0xf9,			// mov rcx, rdi
			0x48, 0x89, 0xf2,			// mov rdx, rsi
			0x48, 0x83, 0xec, 0x28,		// sub rsp, 40: shadow space, alignment
			0x48, 0xb8 };				// movabs rax, pf
		static const unsigned char tail[] = {
			0xff, 0xd0,					// call rax
			0x48, 0x83, 0xc4, 0x28,		// add rsp, 40
			0xc3 };						// ret
		memcpy(p, head, sizeof(head));
		memcpy(p + sizeof(head), &pf, 8);
		memcpy(p + sizeof(head) + 8, tail, sizeof(tail));
		FlushInstructionCache(GetCurrentProcess(), p, size);
		do_convention_call_instance_copy = p;
	}

public:

	default_call_conv_pf_t default_call_conv_ptr() const { return (default_call_conv_pf_t) do_convention_call_instance_copy; }

	#elif defined(__MINGW32__) && !defined(__aarch64__) && !defined(_M_ARM64)
	
	#define NVMEMFUN_THUNK_DEBUG 0
	
private:
	#ifdef __MINGW64__
	#define DO_CONVENTION_CALL_PF_PLACEHOLDER 0x123456789abcdef0
	#else
	#define DO_CONVENTION_CALL_PF_PLACEHOLDER 0x12345678
	#endif

	#define DO_CONVENTION_CALL_STATICS
	static bool do_convention_call_init_done;
	static int do_convention_call_code_len;
	static int do_convention_call_pf_offset;
	unsigned char * do_convention_call_instance_copy;
	
	static void init_do_convention_call() {
		if (do_convention_call_init_done) return;
		
		const int max_code_bytes = 100;
		#ifdef __MINGW64__
		const unsigned char last_code_byte_value = 0xff; // JMP
		#else
		const unsigned char last_code_byte_value = 0xc3;
		#endif
		
		// figure out the size of the function
		unsigned char * func_pos = (unsigned char *) &do_convention_call;
		int i;
		for (i = 0; i < max_code_bytes; i++) {
			if (func_pos[i] == last_code_byte_value) {
				break;
			}
		}
		do_convention_call_code_len = i + 1;

		#if NVMEMFUN_THUNK_DEBUG
		printf("do_convention_call func size %d ", do_convention_call_code_len);
		#endif
		
		// find the position of the pf placeholder in the function
		int placeholder_matches = 0;
		for (i = 0; i < do_convention_call_code_len - 3; i++) {
			pf_t * cur_ptr = (pf_t*)(func_pos + i);
			if (*cur_ptr == (pf_t) DO_CONVENTION_CALL_PF_PLACEHOLDER) {
				do_convention_call_pf_offset = i;
		#if NVMEMFUN_THUNK_DEBUG
				printf("ptr pos offset %x", (uint32)cur_ptr - (uint32)func_pos);
		#endif
				++placeholder_matches;
			}
		}

		#if NVMEMFUN_THUNK_DEBUG
		printf("\n");
		fflush(stdout);
		#endif

		assert(placeholder_matches == 1);
		
		do_convention_call_init_done = true;
	}
	
	void init_func() {
		if (!do_convention_call_init_done) {
			init_do_convention_call();
		}
		
		// copy do_convention_call and patch in the address of pf
		
		do_convention_call_instance_copy = (unsigned char *)VirtualAlloc(NULL, do_convention_call_code_len, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		// Thunk buffer needs to be around while default_call_conv_ptr() is still in use,
		// longer than nv_mem_fun1_t lifetime
		//FIXME track the lifetime of this
		if (do_convention_call_instance_copy == NULL) return;
		unsigned char * func_pos = (unsigned char *) &do_convention_call;
		memcpy((void *)do_convention_call_instance_copy, func_pos, do_convention_call_code_len);
			
		// replace byte sequence in buf copy
		*(pf_t*)(do_convention_call_instance_copy + do_convention_call_pf_offset) = pf;
		
		#if NVMEMFUN_THUNK_DEBUG	
		printf("patching do_convention_call to %x; func size %d ", do_convention_call_instance_copy, do_convention_call_code_len);
		for (int i = 0 ; i < do_convention_call_code_len; i ++) {
			printf("%02x ", do_convention_call_instance_copy[i]);
		}
		printf("\n");
		fflush(stdout);
		#endif

		vm_protect(do_convention_call_instance_copy, do_convention_call_code_len, VM_PAGE_READ | VM_PAGE_EXECUTE);
	}

	// Cheesy thunk solution to adapt the calling convention:
	// do_convention_call accepts the default calling convention and calls pf with PF_CONVENTION
	// Each instance makes its own copy of do_convention_call in a buffer and patches the address of pf into it
	static R do_convention_call(T * obj, A x) {
		pf_t fn = (pf_t) DO_CONVENTION_CALL_PF_PLACEHOLDER;
		return (*fn)(obj, x);		
	}
	
public:

	default_call_conv_pf_t default_call_conv_ptr() const { return (default_call_conv_pf_t) do_convention_call_instance_copy; }
	
	#else 

	pf_t ptr() const { return pf; }
	pf_t default_call_conv_ptr() const { return pf; }

	#endif
	
	
};

template< class R, class T, class A >
class const_nv_mem_fun1_t : public nv_binary_function<T, A, R> {
	typedef R (T::*pmf_t)(A);
	typedef R (* PF_CONVENTION pf_t)(T *, A x);
	pf_t const pf;
public:
	const_nv_mem_fun1_t(pmf_t const pmf) : pf(nv_mem_fun_of<pmf_t, pf_t>(pmf)) {}
	R operator()(const T *p, A x) const { return (*pf)(p, x); }
	pf_t ptr() const { return pf; }
	pf_t default_call_conv_ptr() const { return pf; }
};

#else

template< class R, class T >
class nv_mem_fun_t : public nv_unary_function<T, R> {
	typedef R (T::*pmf_t)();
	pmf_t pf;
public:
	nv_mem_fun_t(R (T::*pmf)()) : pf(pmf) {}
	R operator()(T *p) const { return (p->*pf)(); }
	pmf_t ptr() const { return pf; }
};

template< class R, class T >
class const_nv_mem_fun_t : public nv_unary_function<T, R> {
	typedef R (T::*pmf_t)() const;
	pmf_t pf;
public:
	const_nv_mem_fun_t(R (T::*pmf)() const) : pf(pmf) {}
	R operator()(const T *p) const { return (p->*pf)(); }
	pmf_t ptr() const { return pf; }
};

template< class R, class T, class A >
class nv_mem_fun1_t : public nv_binary_function<T, A, R> {
	typedef R (T::*pmf_t)(A);
	pmf_t pf;
public:
	nv_mem_fun1_t(R (T::*pmf)(A)) : pf(pmf) {}
	R operator()(T *p, A x) const { return (p->*pf)(x); }
	pmf_t ptr() const { return pf; }
};

template< class R, class T, class A >
class const_nv_mem_fun1_t : public nv_binary_function<T, A, R> {
	typedef R (T::*pmf_t)(A) const;
	pmf_t pf;
public:
	const_nv_mem_fun1_t(R (T::*pmf)(A) const) : pf(pmf) {}
	R operator()(const T *p, A x) const { return (p->*pf)(x); }
	pmf_t ptr() const { return pf; }
};

#endif

template< class R, class T >
inline nv_mem_fun_t<R, T> nv_mem_fun(R (T::*pmf)()) {
	return nv_mem_fun_t<R, T>(pmf);
}

template< class R, class T >
inline const_nv_mem_fun_t<R, T> nv_mem_fun(R (T::*pmf)() const) {
	return const_nv_mem_fun_t<R, T>(pmf);
}

template< class R, class T, class A >
inline nv_mem_fun1_t<R, T, A> nv_mem_fun(R (T::*pmf)(A)) {
	return nv_mem_fun1_t<R, T, A>(pmf);
}

template< class R, class T, class A >
inline const_nv_mem_fun1_t<R, T, A> nv_mem_fun(R (T::*pmf)(A) const) {
	return const_nv_mem_fun1_t<R, T, A>(pmf);
}

#endif /* NVMEMFUN_H */
