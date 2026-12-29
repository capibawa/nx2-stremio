#include <stdint.h>

/* bionic stores some things relative to the thread pointer that are actually part of the ABI.
 * Some of these locations we can install our data at, some we cannot. Hopefully all the ones
 * any app decided are ABI are in the former category (or are compatible with glibc/musl ABI)
 *
 * So far, we've seen apps using -fstack-protect, resulting in accesses to (tp + 5).
 * this is what gnueabi programs do on x86(_64) as well, and on aarch64 we can control
 * the stack guard value (mainly to make sure it stays constant)
 */
/* this is the **ONLY** thread-local variable in the main executable, which means it has a well-known placement relative to the thread pointer */
/* clang-format off */
_Thread_local uintptr_t TLS[] = {
	/* these are occupied by musl/glibc internal structures */
	/* (tp - 3) =    0xXXXXXXXXXXXXXXXX */ // TLS_SLOT_STACK_MTE
	/* (tp - 2) =    0xXXXXXXXXXXXXXXXX */ // TLS_SLOT_NATIVE_BRIDGE_GUEST_STATE
	/* (tp - 1) =    0xXXXXXXXXXXXXXXXX */ // TLS_SLOT_BIONIC_TLS
	/* dtv (per spec) */
	/* (tp + 0) =    0xXXXXXXXXXXXXXXXX */ // TLS_SLOT_DTV
	/* internal on glibc, seems to be unused on musl */
	/* (tp + 1) =    0xXXXXXXXXXXXXXXXX */ // TLS_SLOT_THREAD_ID
	/* PT_TLS of main executable gets copied here (so this array!) */
	/* (tp + 2) = */ 0x5555555555555555,   // TLS_SLOT_APP
	/* (tp + 3) = */ 0x5555555555555555,   // TLS_SLOT_OPENGL
	/* (tp + 4) = */ 0x5555555555555555,   // TLS_SLOT_OPENGL_API
	/* (tp + 5) = */ 0x5555555555555555,   // TLS_SLOT_STACK_GUARD
	/* (tp + 6) = */ 0x5555555555555555,   // TLS_SLOT_SANITIZER
	/* (tp + 7) = */ 0x5555555555555555,   // TLS_SLOT_ART_THREAD_SELF
};
/* clang-format on */
