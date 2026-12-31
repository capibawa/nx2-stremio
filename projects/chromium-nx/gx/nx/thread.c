/* Changed in December 2026 to run Stremio on the Switch 2. */
/* thread.c - threads, locks and the cores they run on. */
#include <errno.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"

#define THREAD_STACK (2UL << 20)

/* The cores our threads may run on: those the system gives the program
 * (svcGetInfo). */
u64 nx_cores = 0x7;
int nx_core_list[64] = { 0, 1, 2 }, nx_core_count = 3;

void nx_cores_init(void)
{
	u64 mask = 0;

	if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) && mask) {
		nx_cores = mask;
	}
	nx_core_count = 0;
	for (int i = 0; i < 64; i++)
		if (nx_cores >> i & 1)
			nx_core_list[nx_core_count++] = i;
}

struct start {
	Thread thread;         /* first: threadGetSelf() of the thread finds this */
	void (*fn)(void *);
	void *arg;
	struct start *next;    /* among the threads that ended */
};

/* A thread cannot give back its own stack and its record in the kernel; the
 * ones that ended wait here for another thread to do it. A program playing
 * videos goes through hundreds of short-lived threads, a megabyte of stack
 * each, and the kernel counts the threads a process may have. */
static struct start *ended;
static Mutex ended_lock;

static void forget_thread(Handle handle);

void nx_bury_threads(void)
{
	struct start *s;

	mutexLock(&ended_lock);
	s = ended;
	ended = NULL;
	mutexUnlock(&ended_lock);
	while (s) {
		struct start *next = s->next;

		/* It is on its way out, if not out already. */
		threadWaitForExit(&s->thread);
		forget_thread(s->thread.handle);
		threadClose(&s->thread);
		free(s);
		s = next;
	}
}

static int next_core;

/* Every thread of the process, by its handle: when everything stops, where
 * each of them is is all there is to go by (see nx_report_stuck()). */
struct known nx_known[MAX_KNOWN];

void nx_know_thread(Handle handle, const char *what)
{
	for (int i = 0; i < MAX_KNOWN; i++) {
		Handle none = 0;

		if (__atomic_compare_exchange_n(&nx_known[i].handle, &none, handle, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
			nx_known[i].what = what;
			nx_known[i].used_ns = 0;
			break;
		}
	}
}

int nx_count_threads(void)
{
	int count = 0;

	for (int i = 0; i < MAX_KNOWN; i++)
		count += nx_known[i].handle != 0;
	return count;
}

static void forget_thread(Handle handle)
{
	for (int i = 0; i < MAX_KNOWN; i++)
		if (nx_known[i].handle == handle)
			nx_known[i].handle = 0;
}

static void thread_start(void *p)
{
	struct start *s = p;

	s->fn(s->arg);
}

int nx_thread_start(void (*fn)(void *), void *arg, size_t stack)
{
	struct start *s = malloc(sizeof(*s));   /* lives as long as the thread */
	int core = nx_core_list[__atomic_fetch_add(&next_core, 1, __ATOMIC_RELAXED) % nx_core_count];
	Result rc;

	if (!s)
		return -1;
	nx_bury_threads();
	s->fn = fn;
	s->arg = arg;
	rc = threadCreate(&s->thread, thread_start, s, NULL, stack, GUEST_PRIO, core);
	/* Horizon has 96 threads for the whole process, and a program
	 * with many workers went past them: refused, its
	 * pthread_create() failed and it ended. Its pools give back the
	 * threads they no longer use: one of them is waited for, a while. */
	for (int tries = 0; rc == 0x10801 /* the kernel's LimitReached */ && tries < 100; tries++) {
		if (!tries)
			host_log("gx: no thread left (%d of them): waiting for one\n", nx_count_threads());
		svcSleepThread(100000000ULL);
		nx_bury_threads();
		rc = threadCreate(&s->thread, thread_start, s, NULL, stack, GUEST_PRIO, core);
		if (R_SUCCEEDED(rc))
			host_log("gx: a thread was free after %d ms\n", (tries + 1) * 100);
	}
	if (R_SUCCEEDED(rc)) {
		/* It starts on its core but may run on any of the three: a thread
		 * tied to one core waits for the others tied to it, a time slice
		 * at a time, while the other cores sit idle (the picture ran at 28
		 * frames a second with no thread above 40% of a processor). */
		svcSetThreadCoreMask(s->thread.handle, core, nx_cores);
		nx_know_thread(s->thread.handle, "ours");
		rc = threadStart(&s->thread);
		if (R_FAILED(rc))
			threadClose(&s->thread);
	}
	if (R_FAILED(rc)) {
		host_log("gx: cannot start a thread (%#x), with %d of them\n", rc, nx_count_threads());
		free(s);
		return -1;
	}
	return 0;
}

/* Threads that libraries start with pthread_create() and no stack size
 * (the graphics driver's, say) get 128 KB from libounce: 1 MB here,
 * for the reason of THREAD_STACK. build-nx.sh links with
 * --wrap=__syscall_thread_create. */
struct __pthread_t;
int __real___syscall_thread_create(struct __pthread_t **thread, void *(*func)(void *), void *arg,
				   void *stack_addr, size_t stack_size);

/* A library's thread (the graphics driver's, the video decoder's) runs on any of
 * the cores, as ours do: libnx starts it on the program's first core alone,
 * where all of them then took turns. The graphics driver may give the GPU its
 * work from a thread of its own, which goes before the guest's and the
 * video decoder's, as wl_thread() does. */
struct library_thread {
	void *(*func)(void *);
	void *arg;
	int first;
};

static const char library[] = "library";
Handle nx_screen_thread;               /* the one that draws (screen.c) */

static void *library_thread_start(void *p)
{
	struct library_thread t = *(struct library_thread *)p;
	Handle me = threadGetCurHandle();
	void *ret;

	free(p);
	svcSetThreadCoreMask(CUR_THREAD_HANDLE, -3, nx_cores);
	if (t.first)
		svcSetThreadPriority(CUR_THREAD_HANDLE, GUEST_PRIO - 1);
	nx_know_thread(me, library);
	ret = t.func(t.arg);
	forget_thread(me);
	return ret;
}

/* Whether the app started a thread, and not we. */
static int is_apps(Handle handle)
{
	if (gx_main_thread && gx_main_thread->host_id == handle)   /* not in the table */
		return 1;
	for (int i = 0; i < GX_MAX_THREADS; i++)
		if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread && gx_tp_tab[i].thread->host_id == handle)
			return 1;
	return 0;
}

/* What all threads did since the last time. Of one that has ended meanwhile the
 * system does not say it any more: it is left out. */
struct thread_use nx_count_thread_use(void)
{
	struct thread_use use = { 0 };

	for (int i = 0; i < MAX_KNOWN; i++) {
		struct known *k = &nx_known[i];
		Handle handle = k->handle;
		u64 before = k->used_ns, now = handle ? host_thread_cpu_ns(handle) : 0;

		if (now <= before)
			continue;
		k->used_ns = now;
		*(k->what == library ? &use.libraries : is_apps(handle) ? &use.app : &use.ours) += now - before;
	}
	return use;
}

int __wrap___syscall_thread_create(struct __pthread_t **thread, void *(*func)(void *), void *arg,
				   void *stack_addr, size_t stack_size)
{
	struct library_thread *t = malloc(sizeof(*t));
	int ret;

	if (!stack_addr && !stack_size)
		stack_size = 1UL << 20;
	/* Which, by the address of its function (gx.map names it from the
	 * base the fault reports give): the driver's threads are among them. */
	extern char _start[];

	if (nx_profiling)
		host_log("gx: a library starts a thread at %p (gx at %p), %lu KB of stack\n", (void *)func,
		 (void *)_start, (unsigned long)(stack_size >> 10));
	if (!t)
		return __real___syscall_thread_create(thread, func, arg, stack_addr, stack_size);
	t->func = func;
	t->arg = arg;
	t->first = threadGetCurHandle() == nx_screen_thread;
	ret = __real___syscall_thread_create(thread, library_thread_start, t, stack_addr, stack_size);
	if (ret)
		free(t);
	return ret;
}

int host_thread_start(void (*fn)(void *), void *arg)
{
	return nx_thread_start(fn, arg, THREAD_STACK);
}

void host_thread_exit(void)
{
	struct start *s = (struct start *)threadGetSelf();

	mutexLock(&ended_lock);
	s->next = ended;
	ended = s;
	mutexUnlock(&ended_lock);
	threadExit();
	__builtin_unreachable();
}

void host_yield(void) { svcSleepThread(YieldType_WithCoreMigration); }

/*
 * Every syscall of the kernel, the guest's and ours, runs at the kernel's
 * priority (the NRO is linked with --wrap=lkl_syscall). The kernel has one
 * processor, which threads hand to each other through semaphores; a guest
 * thread woken to take it had to wait for its core, busy with guest threads
 * of the same priority as itself, and a syscall took half a millisecond when
 * the guest was busy. And one of our threads below the kernel's priority
 * that held that processor was kept off its core by those that wanted it.
 */
#define KERNEL_PRIO 0x2C

long __real_lkl_syscall(long no, long *params);

long __wrap_lkl_syscall(long no, long *params)
{
	s32 prio = KERNEL_PRIO;
	long ret;

	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio <= KERNEL_PRIO)
		return __real_lkl_syscall(no, params);
	svcSetThreadPriority(CUR_THREAD_HANDLE, KERNEL_PRIO);
	ret = __real_lkl_syscall(no, params);
	svcSetThreadPriority(CUR_THREAD_HANDLE, prio);
	return ret;
}

/* What the guest asks of a thread's priority (gsys.c): 0 as the others, 1
 * before them (threads that ask for it with a nice value below 0), 2 before those too (real time: audio). Horizon only
 * time-slices GUEST_PRIO, so a thread above it runs until it waits: only
 * threads that wait often are put there. Syscalls still run at KERNEL_PRIO
 * (__wrap_lkl_syscall() restores what was there). */
int host_thread_priority(uint64_t thread, int level)
{
	static const int prio[] = { GUEST_PRIO, GUEST_PRIO - 1, GUEST_PRIO - 2 };

	if (level < 0 || level > 2)
		return -1;
	return R_FAILED(svcSetThreadPriority((Handle)thread, prio[level])) ? -1 : 0;
}

void nx_in_kernel(int in)
{
	svcSetThreadPriority(CUR_THREAD_HANDLE, in ? KERNEL_PRIO : GUEST_PRIO);
}

uint64_t host_thread_self(void) { return threadGetCurHandle(); }

uint64_t host_thread_cpu_ns(uint64_t thread)
{
	u64 ticks = 0;

	/* On every core (-1). */
	if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, (Handle)thread, (u64)-1)))
		return 0;
	return armTicksToNs(ticks);
}

struct host_lock { Mutex m; };
struct host_cond { CondVar c; };

struct host_lock *host_lock_new(void)
{
	struct host_lock *l = malloc(sizeof(*l));

	mutexInit(&l->m);
	return l;
}

void host_lock_acquire(struct host_lock *l) { mutexLock(&l->m); }
void host_lock_release(struct host_lock *l) { mutexUnlock(&l->m); }

struct host_cond *host_cond_new(void)
{
	struct host_cond *c = malloc(sizeof(*c));

	condvarInit(&c->c);
	return c;
}

int host_cond_wait(struct host_cond *c, struct host_lock *l, int64_t ns)
{
	if (ns < 0) {
		condvarWait(&c->c, &l->m);
		return 0;
	}
	return R_FAILED(condvarWaitTimeout(&c->c, &l->m, ns));
}

void host_cond_signal(struct host_cond *c) { condvarWakeOne(&c->c); }

/* Lets a thread run on any of the three cores, keeping the one it prefers.
 * Horizon does not share a core between threads of one priority: whoever runs
 * keeps it until it waits for something, and the others tied to that core
 * wait for as long. A start that hung now and then, + doing nothing, was
 * that: the main thread, the kernel's threads and ours were all tied to one
 * core. */
void nx_free_cores(Handle thread)
{
	svcSetThreadCoreMask(thread, -3, nx_cores);
}

void nx_kernel_thread(Handle thread, const char *what)
{
	nx_free_cores(thread);
	nx_know_thread(thread, what);
}

/* A thread of ours that lasts as long as the program. */
Result nx_thread_helper(const char *what, void (*run)(void *), size_t stack, int priority)
{
	Thread *thread = calloc(1, sizeof(*thread));   /* it needs this for as long */
	Result rc = thread ? threadCreate(thread, run, NULL, NULL, stack, priority, -2)
			   : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);

	if (R_FAILED(rc)) {
		free(thread);
		return rc;
	}
	nx_kernel_thread(thread->handle, what);
	return threadStart(thread);
}
