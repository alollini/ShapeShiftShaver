#if defined(__x86_64__)
#if defined(_WIN64)
	/* 64-bit Windows (0.1.64): the same Intel-Mac ops. Windows' long is 32
	   bits; the generated code uses it for pointer-sized values */
	#define long intptr_t
	#include "basic-dyngen-ops-x86_64_macos.hpp"
	#undef long
#elif defined(__APPLE__) || defined(KP_MACOS_OPS) || defined(SSS_NOZERO)	/* KP_MACOS_OPS: tools/kprobe tests them on Linux; SSS_NOZERO: Linux without address 0 */
	#include "basic-dyngen-ops-x86_64_macos.hpp"
#else
	#include "basic-dyngen-ops-x86_64.hpp"
#endif
#elif defined(__i386__)
	#include "basic-dyngen-ops-x86_32.hpp"
#elif defined(__aarch64__)
	/* hand-written arm64 ops (PocketShaver, gen-arm64-ops.py) */
	#include "basic-dyngen-ops-arm64.hpp"
#else
	#error Unknown platform
#endif
