#if defined(__x86_64__)
#if defined(__APPLE__) || defined(KP_MACOS_OPS) || defined(SSS_NOZERO)	/* KP_MACOS_OPS: tools/kprobe tests them on Linux; SSS_NOZERO: Linux without address 0 */
	#include "ppc-dyngen-ops-x86_64_macos.hpp"
#else
	#include "ppc-dyngen-ops-x86_64.hpp"
#endif
#elif defined(__i386__)
	#include "ppc-dyngen-ops-x86_32.hpp"
#elif defined(__aarch64__)
	/* hand-written arm64 ops (PocketShaver, gen-arm64-ops.py) */
	#include "ppc-dyngen-ops-arm64.hpp"
#else
	#error Unknown platform
#endif
