/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * kernel.c - what LKL, the Linux kernel, asks of the console: threads, locks,
 * time and memory, with libnx's. main.c starts the kernel with it.
 */
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include "nx.h"
#include "iomem.h"
#include "jmp_buf.h"

#define STACK 0x40000
#define PRIORITY 0x2C
/* The timer is the tick of Linux's scheduler. At the priority of the kernel's
 * other threads it did not run while they held the core, and the kernel did not
 * start. */
#define TIMER_PRIORITY 0x20
#define DEFAULT_CORE (-2)

unsigned long nx_kernel_counts[KERNEL_COUNTS];
#define COUNT(what) __atomic_add_fetch(&nx_kernel_counts[what], 1, __ATOMIC_RELAXED)

/* ---------- semaphores ---------- */

/* Not libnx's: an up that comes before the down has to count. */
struct lkl_sem {
	Mutex lock;
	CondVar changed;
	int count;
};

static struct lkl_sem *sem_alloc(int count)
{
	struct lkl_sem *s = calloc(1, sizeof(*s));

	if (s)
		s->count = count;
	return s;
}

static void sem_free(struct lkl_sem *s)
{
	free(s);
}

static void sem_up(struct lkl_sem *s)
{
	COUNT(KERNEL_SEM_UP);
	mutexLock(&s->lock);
	s->count++;
	condvarWakeOne(&s->changed);
	mutexUnlock(&s->lock);
}

static void sem_down(struct lkl_sem *s)
{
	COUNT(KERNEL_SEM_DOWN);
	mutexLock(&s->lock);
	if (!s->count)
		COUNT(KERNEL_SEM_WAIT);
	while (!s->count)
		condvarWait(&s->changed, &s->lock);
	s->count--;
	mutexUnlock(&s->lock);
}

/* ---------- mutexes ---------- */

struct lkl_mutex {
	int recursive;
	Mutex once;
	RMutex again;
};

static struct lkl_mutex *mutex_alloc(int recursive)
{
	struct lkl_mutex *m = calloc(1, sizeof(*m));

	if (m)
		m->recursive = recursive;
	return m;
}

static void mutex_free(struct lkl_mutex *m)
{
	free(m);
}

static void mutex_lock(struct lkl_mutex *m)
{
	COUNT(KERNEL_MUTEX_LOCK);
	if (m->recursive)
		rmutexLock(&m->again);
	else
		mutexLock(&m->once);
}

static void mutex_unlock(struct lkl_mutex *m)
{
	if (m->recursive)
		rmutexUnlock(&m->again);
	else
		mutexUnlock(&m->once);
}

/* ---------- threads ---------- */

static lkl_thread_t thread_create(void (*run)(void *), void *arg)
{
	Thread *t = malloc(sizeof(*t));
	Result rc;

	COUNT(KERNEL_THREAD_CREATE);
	if (!t)
		return 0;
	rc = threadCreate(t, run, arg, NULL, STACK, PRIORITY, DEFAULT_CORE);
	/* Horizon's 96 threads for the process may all be taken: one is waited
	 * for, a while, as for the guest's (thread.c, nx_thread_start()). */
	for (int tries = 0; rc == 0x10801 /* LimitReached */ && tries < 100; tries++) {
		svcSleepThread(100000000ULL);
		rc = threadCreate(t, run, arg, NULL, STACK, PRIORITY, DEFAULT_CORE);
	}
	if (R_FAILED(rc)) {
		free(t);
		return 0;
	}
	if (R_FAILED(threadStart(t))) {
		threadClose(t);
		free(t);
		return 0;
	}
	nx_kernel_thread(t->handle, "kernel");
	return (lkl_thread_t)t;
}

/* Horizon has no such thing. The few threads that nobody joins are the
 * kernel's own, which last as long as it does. */
static void thread_detach(void)
{
}

static int thread_join(lkl_thread_t id)
{
	Thread *t = (Thread *)id;

	/* 0: one that could not be made. The kernel's way back from that joins
	 * it all the same. */
	if (!t || R_FAILED(threadWaitForExit(t)))
		return -1;
	threadClose(t);
	free(t);
	return 0;
}

static lkl_thread_t thread_self(void)
{
	return (lkl_thread_t)threadGetSelf();
}

static int thread_equal(lkl_thread_t a, lkl_thread_t b)
{
	return a == b;
}

static void *thread_stack(unsigned long *size)
{
	Thread *t = threadGetSelf();

	if (!t)
		return NULL;
	if (size)
		*size = t->stack_sz;
	return t->stack_mirror;
}

/* ---------- a thread's own data ---------- */

struct lkl_tls_key {
	s32 slot;
};

static struct lkl_tls_key *tls_alloc(void (*destructor)(void *))
{
	struct lkl_tls_key *k = malloc(sizeof(*k));

	if (!k)
		return NULL;
	k->slot = threadTlsAlloc(destructor);
	if (k->slot < 0) {
		free(k);
		return NULL;
	}
	return k;
}

static void tls_free(struct lkl_tls_key *k)
{
	threadTlsFree(k->slot);
	free(k);
}

static int tls_set(struct lkl_tls_key *k, void *data)
{
	threadTlsSet(k->slot, data);
	return 0;
}

static void *tls_get(struct lkl_tls_key *k)
{
	return threadTlsGet(k->slot);
}

/* ---------- memory ---------- */

static void *page_alloc(unsigned long size)
{
	return memalign(0x1000, size);
}

static void page_free(void *addr, unsigned long size)
{
	free(addr);
}

/* ---------- time ---------- */

static unsigned long long now(void)
{
	return armTicksToNs(armGetSystemTick());
}

/* A thread that waits for as long as it was last told to. */
struct timer {
	Mutex lock;
	CondVar changed;
	Thread thread;
	int armed, stop;
	u64 delta;
	void (*due)(void);
};

static void timer_thread(void *arg)
{
	struct timer *t = arg;

	mutexLock(&t->lock);
	while (!t->stop) {
		if (!t->armed) {
			condvarWait(&t->changed, &t->lock);
			continue;
		}
		t->armed = 0;
		/* Woken before it is due: told of another time, or to stop. */
		if (R_FAILED(condvarWaitTimeout(&t->changed, &t->lock, t->delta)) && !t->stop && !t->armed) {
			mutexUnlock(&t->lock);
			t->due();
			mutexLock(&t->lock);
		}
	}
	mutexUnlock(&t->lock);
}

static void *timer_alloc(void (*due)(void))
{
	struct timer *t = calloc(1, sizeof(*t));

	if (!t)
		return NULL;
	t->due = due;
	/* The kernel handles what the network brings on this thread too, which
	 * takes 16 KB of its stack. */
	if (R_FAILED(threadCreate(&t->thread, timer_thread, t, NULL, STACK, TIMER_PRIORITY, DEFAULT_CORE))) {
		free(t);
		return NULL;
	}
	nx_know_thread(t->thread.handle, "timer");
	if (R_FAILED(threadStart(&t->thread))) {
		threadClose(&t->thread);
		free(t);
		return NULL;
	}
	return t;
}

static int timer_set(void *timer, unsigned long delta)
{
	struct timer *t = timer;

	COUNT(KERNEL_TIMER_SET);
	mutexLock(&t->lock);
	t->delta = delta;
	t->armed = 1;
	condvarWakeOne(&t->changed);
	mutexUnlock(&t->lock);
	return 0;
}

static void timer_free(void *timer)
{
	struct timer *t = timer;

	mutexLock(&t->lock);
	t->stop = 1;
	condvarWakeAll(&t->changed);
	mutexUnlock(&t->lock);
	threadWaitForExit(&t->thread);
	threadClose(&t->thread);
	free(t);
}

/* What is not here is for a kernel with an MMU. */
struct lkl_host_operations lkl_host_ops = {
	.print = nx_kernel_print,
	.panic = nx_kernel_panic,

	.sem_alloc = sem_alloc,
	.sem_free = sem_free,
	.sem_up = sem_up,
	.sem_down = sem_down,

	.mutex_alloc = mutex_alloc,
	.mutex_free = mutex_free,
	.mutex_lock = mutex_lock,
	.mutex_unlock = mutex_unlock,

	.thread_create = thread_create,
	.thread_detach = thread_detach,
	.thread_exit = threadExit,
	.thread_join = thread_join,
	.thread_self = thread_self,
	.thread_equal = thread_equal,
	.thread_stack = thread_stack,

	.tls_alloc = tls_alloc,
	.tls_free = tls_free,
	.tls_set = tls_set,
	.tls_get = tls_get,

	.mem_alloc = malloc,
	.mem_free = free,
	.page_alloc = page_alloc,
	.page_free = page_free,

	.time = now,
	.timer_alloc = timer_alloc,
	.timer_set_oneshot = timer_set,
	.timer_free = timer_free,

	.ioremap = lkl_ioremap,
	.iomem_access = lkl_iomem_access,

	.jmp_buf_set = jmp_buf_set,
	.jmp_buf_longjmp = jmp_buf_longjmp,

	.memcpy = memcpy,
	.memset = memset,
	.memmove = memmove,
};
