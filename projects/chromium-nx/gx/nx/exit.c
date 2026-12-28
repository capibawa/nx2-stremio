/* Changed in December 2026 to run Stremio on the Switch 2. */
/* exit.c - the end: what stops the program, and how it leaves nothing behind. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"

volatile int nx_finished;
int nx_quit_wanted;   /* the program ended */

/* Something died that the guest cannot go on without: the main thread then
 * says so on the screen, where the app's last picture would otherwise
 * stay as if it had frozen, and ends the program. nx_ran_out: memory was
 * refused before it, the likely reason. */
volatile int nx_crashed, nx_ran_out;

/*
 * Ends of the process on purpose: abort() (a Rust panic of the GL driver's
 * shader compiler ends there), a failed assert(), diagAbortWithResult(),
 * exit(). On the Switch 2 the system then says only that the program
 * closed: the log is told who called first, with the frames above as far
 * as they can be followed, for gx.map to name (addresses from gx's base).
 * build-nx.sh links with --wrap for each.
 */
static void say_who_ends(const char *what, void *caller)
{
	extern char _start[];
	uintptr_t *fp = __builtin_frame_address(0);

	host_log("\ngx: %s, called from %p (gx at %p), on thread %p\n", what, caller, (void *)_start,
		 (void *)threadGetSelf());
	for (int i = 0; i < 24 && fp && !((uintptr_t)fp & 15); i++) {
		uintptr_t *next = (uintptr_t *)fp[0];

		host_log("gx:   frame %d: return to %p\n", i, (void *)fp[1]);
		if (next <= fp || (uintptr_t)next - (uintptr_t)fp > (16UL << 20))
			break;
		fp = next;
	}
	nx_sync_log();
}

void __real_abort(void) __attribute__((noreturn));
void __wrap_abort(void)
{
	say_who_ends("abort()", __builtin_return_address(0));
	__real_abort();
}

void __real___assert_func(const char *file, int line, const char *func, const char *expr)
	__attribute__((noreturn));
void __wrap___assert_func(const char *file, int line, const char *func, const char *expr)
{
	host_log("\ngx: assertion failed: %s, %s:%d (%s)\n", expr ? expr : "?", file ? file : "?", line,
		 func ? func : "?");
	say_who_ends("assert()", __builtin_return_address(0));
	__real___assert_func(file, line, func, expr);
}

void __real_diagAbortWithResult(Result res) __attribute__((noreturn));
void __wrap_diagAbortWithResult(Result res)
{
	host_log("\ngx: diagAbortWithResult(%#x)\n", res);
	say_who_ends("diagAbortWithResult()", __builtin_return_address(0));
	__real_diagAbortWithResult(res);
}

/* The rest end the program without a word: libounce's locks break it off when
 * the kernel refuses them. The log's own lock may be the one, or be held by a
 * thread that will not run again. */
static void say_last_words(const char *what, void *caller)
{
	static int saying;

	if (__atomic_exchange_n(&saying, 1, __ATOMIC_SEQ_CST))
		return;
	if (!mutexTryLock(&nx_print_lock))
		mutexInit(&nx_print_lock);
	else
		mutexUnlock(&nx_print_lock);
	say_who_ends(what, caller);
}

/*
 * Horizon cannot end a thread from outside, and the Homebrew Menu, which runs
 * in this process after us, wants none left (nx_hand_back()). So each ends itself
 * once `ending` is set, at its next wait for something: these are all the
 * ways there are to wait in what is linked in. At 2 also after any call to a
 * service, for a thread that does nothing else (the network's).
 */
static volatile int ending;
static Handle guard_handle;    /* goes on, as the main thread does: guard() */

/* Every thread but the main one, the libraries' and the kernel's too. A handle
 * may be of one that is gone: its place is for a new one then. */
#define MAX_THREADS 256
static struct {
	Handle handle;
	u32 *volatile key;     /* what it waits for */
} threads[MAX_THREADS + 1];    /* the last: for who is not among them */
static __thread int thread_place;   /* its place there + 1 */

Result __real_svcCreateThread(Handle *out, void *entry, void *arg, void *stack_top, int prio, int cpu);
Result __wrap_svcCreateThread(Handle *out, void *entry, void *arg, void *stack_top, int prio, int cpu)
{
	Result rc = __real_svcCreateThread(out, entry, arg, stack_top, prio, cpu);
	u64 id;

	if (R_FAILED(rc))
		return rc;
	for (int gone = 0; gone < 2; gone++)
		for (int i = 0; i < MAX_THREADS; i++) {
			Handle was = threads[i].handle;

			if ((!was || (gone && R_FAILED(svcGetThreadId(&id, was)))) &&
			    __atomic_compare_exchange_n(&threads[i].handle, &was, *out, false, __ATOMIC_SEQ_CST,
							__ATOMIC_SEQ_CST))
				return rc;
		}
	return rc;   /* nx_hand_back() finds it by the number of threads */
}

static void end_if_over(u32 *lock)
{
	Handle me;

	if (!ending)
		return;
	me = threadGetCurHandle();
	if (me == envGetMainThreadHandle() || me == guard_handle)
		return;
	/* The wait gave it the lock, which another thread may want. */
	if (lock && (*lock & ~0x40000000U) == me)
		mutexUnlock(lock);
	svcExitThread();
}

static void waits_for(u32 *key)
{
	if (!thread_place) {
		Handle me = threadGetCurHandle();

		while (thread_place < MAX_THREADS && threads[thread_place].handle != me)
			thread_place++;
		thread_place++;
	}
	threads[thread_place - 1].key = key;
}

Result __real_svcWaitProcessWideKeyAtomic(u32 *lock, u32 *key, u32 self_tag, u64 timeout);
Result __wrap_svcWaitProcessWideKeyAtomic(u32 *lock, u32 *key, u32 self_tag, u64 timeout)
{
	Result rc;

	waits_for(key);
	end_if_over(lock);
	rc = __real_svcWaitProcessWideKeyAtomic(lock, key, self_tag, timeout);
	waits_for(NULL);
	end_if_over(lock);
	return rc;
}

Result __real_svcWaitSynchronization(s32 *index, const Handle *handles, s32 count, u64 timeout);
Result __wrap_svcWaitSynchronization(s32 *index, const Handle *handles, s32 count, u64 timeout)
{
	Result rc = __real_svcWaitSynchronization(index, handles, count, timeout);

	end_if_over(NULL);
	return rc;
}

void __real_svcSleepThread(s64 ns);
void __wrap_svcSleepThread(s64 ns)
{
	/* In pieces: nothing wakes a thread from its sleep. */
	for (; ns > 100000000; ns -= 100000000) {
		__real_svcSleepThread(100000000);
		end_if_over(NULL);
	}
	__real_svcSleepThread(ns);
	end_if_over(NULL);
}

Result __real_svcSendSyncRequest(Handle session);
Result __wrap_svcSendSyncRequest(Handle session)
{
	Result rc = __real_svcSendSyncRequest(session);

	/* Not in the middle of the log's file, which nx_hand_back() still needs. */
	if (ending > 1 && !mutexIsLockedByCurrentThread(&nx_log_file_lock))
		end_if_over(NULL);
	return rc;
}

static NX_NORETURN void stop_here(void);
void __real_svcExitProcess(void) __attribute__((noreturn));
void __real_svcBreak(u32 reason, uintptr_t address, uintptr_t size);
void __wrap_svcBreak(u32 reason, uintptr_t address, uintptr_t size)
{
	char what[64];

	snprintf(what, sizeof(what), "svcBreak(%#x, %#lx, %lu)", reason, (unsigned long)address, (unsigned long)size);
	say_last_words(what, __builtin_return_address(0));
	if (ending)
		__real_svcExitProcess();   /* on the way out anyway: not as a crash */
	if (reason & BreakReason_NotificationOnlyFlag)
		__real_svcBreak(reason, address, size);
	else
		stop_here();   /* not as a crash either: the system would report it */
}

void __wrap_svcExitProcess(void)
{
	say_last_words("svcExitProcess()", __builtin_return_address(0));
	__real_svcExitProcess();
}

Result __real_svcArbitrateLock(u32 owner, u32 *lock, u32 self_tag);
Result __wrap_svcArbitrateLock(u32 owner, u32 *lock, u32 self_tag)
{
	Result rc = __real_svcArbitrateLock(owner, lock, self_tag);

	end_if_over(lock);
	if (R_FAILED(rc)) {
		char what[128];

		snprintf(what, sizeof(what), "the kernel refuses a lock (%#x): %p, held by %#x, wanted by %#x, now %#x;", rc,
			 (void *)lock, owner, self_tag, *(volatile u32 *)lock);
		say_last_words(what, __builtin_return_address(0));
	}
	return rc;
}

Result __real_svcArbitrateUnlock(u32 *lock);
Result __wrap_svcArbitrateUnlock(u32 *lock)
{
	Result rc = __real_svcArbitrateUnlock(lock);

	if (R_FAILED(rc)) {
		char what[96];

		snprintf(what, sizeof(what), "the kernel refuses to pass on a lock (%#x): %p, now %#x;", rc, (void *)lock,
			 *(volatile u32 *)lock);
		say_last_words(what, __builtin_return_address(0));
	}
	return rc;
}

void __real_exit(int code) __attribute__((noreturn));
void __wrap_exit(int code)
{
	host_log("\ngx: exit(%d)\n", code);
	say_who_ends("exit()", __builtin_return_address(0));
	__real_exit(code);
}

void host_exit(int code)
{
	nx_export_file();
	gmem_report();
	host_log("\ngx: the program exited with code %d. Press + to quit.\n", code);
	nx_sync_log();
	nx_finished = 1;
	/* With a window its last picture stays on the screen, as if it hung:
	 * out, or the error dialog first. */
	if (code)
		nx_crashed = 1;
	else
		__atomic_store_n(&nx_quit_wanted, 1, __ATOMIC_SEQ_CST);
	/* Other guest threads are left alone: Horizon cannot stop them, and
	 * quitting ends the whole process. */
	for (;;)
		svcSleepThread(1000000000ULL);
}

/* Only the thread that aborted stops: the others may still say something. */
static NX_NORETURN void stop_here(void)
{
	nx_report_kernel_use();
	host_log("This thread stops here. Press + to quit.\n");
	nx_sync_log();
	nx_crashed = 1;
	for (;;)
		svcSleepThread(1000000000ULL);
}

void diagAbortWithResult(Result res)
{
	/* Not on the screen if it is the console that fails: this very thread
	 * is the one that would have shown it. */
	if (res == MAKERESULT(Module_Libnx, LibnxError_BadGfxDequeueBuffer))
		nx_console_on = SCREEN_GIVEN;
	host_log("\ngx: the host aborted with result %#x (module %u, description %u), called from %p"
		 " (gx is at %p)\n",
		 res, R_MODULE(res), R_DESCRIPTION(res), __builtin_return_address(0), _start);
	stop_here();
	__builtin_unreachable();
}

void abort(void)
{
	host_log("\ngx: the host called abort(), from %p\n", __builtin_return_address(0));
	stop_here();
	__builtin_unreachable();
}

/* It has said why. Left waiting, the app's last picture would stay. */
void nx_kernel_panic(void)
{
	host_log("gx: the kernel panicked\n");
	stop_here();
}

/* Ends the process. An application (this program installed as a forwarder) has
 * to tell AM it is leaving, as the Homebrew Loader does when a program
 * returns: ended with svcExitProcess() alone, the HOME menu says "the
 * software was closed because an error occurred". AM then ends us. */
void NX_NORETURN nx_leave(void)
{
	AppletType type = appletGetAppletType();

	if (type == AppletType_Application || type == AppletType_SystemApplication) {
		Service *self = appletGetServiceSession_SelfController();

		if (self && serviceIsActive(self) && R_SUCCEEDED(serviceDispatch(self, 0)))
			for (int i = 0; i < 500; i++)
				svcSleepThread(10000000ULL);
	}
	svcExitProcess();
	__builtin_unreachable();
}

/* libounce's own way out (its runtime/init.c, __libnx_exit()), in pieces, to
 * look in between whether it went well. */
void __appInit(void);
void __nx_gpu_exit(void);
void __nx_win_exit(void);
void _serviceGuardCloseAll(void);
void _gsvSyncExit(void);
void _threadReleaseExited(void);
void NX_NORETURN __nx_exit(Result rc, LoaderReturnFn retaddr);

static volatile int handed_back;
static s32 main_priority, main_core;   /* the main thread's, as the loader had them */
static u64 main_cores;

void nx_main_thread_was(void)
{
	svcGetThreadPriority(&main_priority, CUR_THREAD_HANDLE);
	svcGetThreadCoreMask(&main_core, &main_cores, CUR_THREAD_HANDLE);
}

/* A lock that a thread ended with, or a service that does not answer: the
 * process ends then, as it always did. The log is told where, unless its own
 * locks are what the main thread hangs on. */
static void guard(void *arg)
{
	for (int i = 0; i < 750 && !handed_back; i++)
		svcSleepThread(20000000ULL);
	if (handed_back)
		return;
	if (mutexTryLock(&nx_log_file_lock)) {
		mutexUnlock(&nx_log_file_lock);
		if (mutexTryLock(&nx_print_lock)) {
			mutexUnlock(&nx_print_lock);
			host_log("gx: not back to the homebrew menu: no end of it, at\n");
			nx_report_where(envGetMainThreadHandle(), "main");
			nx_sync_log();
		}
	}
	__real_svcExitProcess();
}

/* Ends every thread but this one and guard(). How many would not. */
static int end_threads(void)
{
	int left = 0;

	ending = 1;
	for (int tries = 0; tries < 500; tries++) {
		left = 0;
		for (int i = 0; i < MAX_THREADS; i++) {
			Handle handle = threads[i].handle;
			u32 *key = threads[i].key;
			u64 id;

			if (!handle || handle == guard_handle || R_FAILED(svcGetThreadId(&id, handle)) ||
			    R_SUCCEEDED(svcWaitSynchronizationSingle(handle, 0)))
				continue;
			left++;
			if (key)
				svcSignalProcessWideKey(key, -1);
			svcCancelSynchronization(handle);
		}
		if (!left)
			break;
		if (tries == 20)
			ending = 2;
		/* Those that wait for a lock one of the ended ones has are told
		 * so once its handle is closed. */
		if (tries >= 20)
			_threadReleaseExited();
		svcSleepThread(10000000ULL);
	}
	return left;
}

/*
 * Back to the Homebrew Menu. It runs in this process, in the memory that was
 * ours, and what we leave behind is in its way: its loader ends the process
 * over a thread it does not know, and the menu needs the whole heap. So all of
 * that goes, and is looked at before we return to the loader. Returns if it
 * cannot be: the process has to end then (nx_leave()).
 */
void nx_hand_back(void)
{
	static Thread guard_thread;
	u64 begun = host_now_ns(), threads_free = 0, in_use;
	MemoryInfo info;
	int left;
	Result rc = 0;

	if (!nx_heap_whole || R_FAILED(rc = threadCreate(&guard_thread, guard, NULL, NULL, 0x8000, 0x2B, -2))) {
		host_log("gx: not back to the homebrew menu: %s (%#x)\n",
			 nx_heap_whole ? "no thread to watch over it" : "the heap was not made smaller", rc);
		nx_sync_log();
		return;
	}
	guard_handle = guard_thread.handle;
	threadStart(&guard_thread);

	left = end_threads();
	/* Whoever had these is gone. */
	mutexInit(&nx_print_lock);
	mutexInit(&nx_log_file_lock);
	if (left) {
		host_log("gx: not back to the homebrew menu: %d threads do not end\n", left);
		nx_report_stuck();
		return;
	}
	_threadReleaseExited();
	for (int i = 0; i < 100; i++) {
		svcGetInfo(&threads_free, InfoType_FreeThreadCount, CUR_PROCESS_HANDLE, 0);
		if (threads_free + 1 >= nx_threads_free_before)   /* guard() */
			break;
		svcSleepThread(10000000ULL);
	}
	host_log("gx: the threads ended within %lu ms; the process may have %lu more, %lu when it began\n",
		 (host_now_ns() - begun) / 1000000, threads_free, nx_threads_free_before);
	if (threads_free + 1 < nx_threads_free_before)
		host_log("gx: not back to the homebrew menu: a thread is left\n");
	nx_sync_log();   /* its own thread is gone: from here on nobody else does */
	if (threads_free + 1 < nx_threads_free_before)
		return;

	nx_root_close();
	appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
	appletSetMediaPlaybackState(false);
	nx_sound_close();
	__nx_gpu_exit();
	__nx_win_exit();
	rc = nx_memory_give_back();
	if (R_FAILED(rc)) {
		host_log("gx: not back to the homebrew menu: the memory cannot be given back (%#x)\n", rc);
		nx_sync_log();
		return;
	}
	host_log("gx: back to the homebrew menu, after %lu ms\n", (host_now_ns() - begun) / 1000000);
	nx_sync_log();
	if (nx_log_file)
		fclose(nx_log_file);
	nx_log_file = NULL;
	fsdevUnmountAll();
	_serviceGuardCloseAll();
	_gsvSyncExit();
	handed_back = 1;
	threadWaitForExit(&guard_thread);
	threadClose(&guard_thread);

	/* The services let go when they come to it. */
	for (int i = 0; (in_use = nx_heap_in_use(&info)) && i < 200; i++)
		svcSleepThread(10000000ULL);
	if (in_use) {
		__appInit();
		nx_log_file = fopen(GX_DIR "/log.txt", "a");
		host_log("gx: not back to the homebrew menu: %#lx+%#lx of the heap is in use (type %#x, attributes %#x, "
			 "permission %#x, %u and %u references)\n", info.addr, info.size, info.type, info.attr, info.perm,
			 info.ipc_refcount, info.device_refcount);
		nx_sync_log();
		return;
	}
	svcSetThreadPriority(CUR_THREAD_HANDLE, main_priority);
	svcSetThreadCoreMask(CUR_THREAD_HANDLE, main_core, main_cores);
	__nx_exit(0, envGetExitFuncPtr());
}
