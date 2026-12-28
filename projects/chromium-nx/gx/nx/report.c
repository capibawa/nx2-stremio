/* Changed in December 2026 to run Stremio on the Switch 2. */
/* report.c - what the log gets to find out what is slow or stuck (-p), and the watchdog. */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"
#include "video.h"

int nx_profiling;   /* -p: diagnostics in the log, see nx_watchdog() and nx_profiler() */
static size_t peak_host_heap;

/* What a syscall of the kernel costs here, alone and with a second thread
 * making them at the same time: the floor under everything the guest does. */
static volatile int bench_other_run;

static void bench_other(void *arg)
{
	nx_in_kernel(1);
	while (bench_other_run)
		lkl_sys_getppid();
	bench_other_run = -1;
	host_thread_exit();
}

/* The floor: two threads that wake each other in turn, with what LKL's
 * semaphores are made of (a mutex and a condition variable). */
static struct { Mutex m; CondVar cv; int turn; } pingpong;

static void bench_pong(void *arg)
{
	int n = (int)(long)arg;

	for (int i = 0; i < n; i++) {
		mutexLock(&pingpong.m);
		while (pingpong.turn != 1)
			condvarWait(&pingpong.cv, &pingpong.m);
		pingpong.turn = 0;
		condvarWakeAll(&pingpong.cv);
		mutexUnlock(&pingpong.m);
	}
	host_thread_exit();
}

static void bench_pingpong(void)
{
	int n = 1000;
	uint64_t t0;

	mutexInit(&pingpong.m);
	condvarInit(&pingpong.cv);
	if (host_thread_start(bench_pong, (void *)(long)n))
		return;
	t0 = host_now_ns();
	for (int i = 0; i < n; i++) {
		mutexLock(&pingpong.m);
		pingpong.turn = 1;
		condvarWakeAll(&pingpong.cv);
		while (pingpong.turn != 0)
			condvarWait(&pingpong.cv, &pingpong.m);
		mutexUnlock(&pingpong.m);
	}
	host_log("gx: a thread wakes another in %lu ns\n",
		 (unsigned long)((host_now_ns() - t0) / n / 2));
}

static void bench_clock(const char *where)
{
	host_log("gx: %s: the processor runs at about %u MHz\n", where, nx_processor_mhz());
}

void nx_bench_syscalls(void)
{
	uint64_t t0;
	int n = 2000;

	bench_clock("one thread");
	bench_pingpong();
	nx_in_kernel(1);
	lkl_sys_getppid();
	t0 = host_now_ns();
	for (int i = 0; i < n; i++)
		lkl_sys_getppid();
	host_log("gx: a syscall of the kernel takes %lu ns alone\n",
		 (unsigned long)((host_now_ns() - t0) / n));
	bench_other_run = 1;
	if (host_thread_start(bench_other, NULL))
		return;
	svcSleepThread(20000000ULL);
	{
		static const char *const names[KERNEL_COUNTS] = {
			"sem_up", "sem_down", "sem_down that waited", "timer_set", "mutex_lock", "thread_create"
		};
		unsigned long before[KERNEL_COUNTS], calls = 0;

		memcpy(before, nx_kernel_counts, sizeof(before));
		t0 = host_now_ns();
		for (int i = 0; i < n; i++)
			lkl_sys_getppid();
		host_log("gx: and %lu ns with another thread making them too\n",
			 (unsigned long)((host_now_ns() - t0) / n));
		/* Both threads' calls: about twice ours. */
		calls = 2 * n;
		for (int i = 0; i < KERNEL_COUNTS; i++) {
			unsigned long hundredths = (nx_kernel_counts[i] - before[i]) * 100 / calls;

			host_log("gx: per syscall then: %lu.%02lu %s\n", hundredths / 100, hundredths % 100, names[i]);
		}
	}
	bench_other_run = 0;
	while (bench_other_run != -1)
		svcSleepThread(1000000ULL);
	nx_in_kernel(0);
}

/* What the process costs the kernel: it keeps a record per run of pages that
 * are mapped alike, out of a store that every program on the console shares,
 * and things start failing (IPC first) when the store runs dry. */
void nx_report_kernel_use(void)
{
	struct kernel_use use = nx_count_kernel_use();
	int handles = 0;

	for (int i = 0; i < MAX_SHARED_HANDLES; i++)
		handles += nx_shared_handles[i] != 0;
	host_log("gx: kernel memory blocks: %lu (%lu guest, %lu shared, %lu heap); "
		 "%d shared objects; %lu MB of the pool free\n",
		 use.blocks, use.code, use.shared, use.heap, handles, (unsigned long)(nx_pool_free >> 8));
	host_log("gx: guest blocks by size: %lu up to 16 KB, %lu to 256 KB, %lu to 2 MB, %lu larger; "
		 "by use: %lu nothing, %lu read, %lu write, %lu run\n",
		 use.sizes[0], use.sizes[1], use.sizes[2], use.sizes[3],
		 use.perms[0], use.perms[1], use.perms[2], use.perms[3]);
	{
		/* What the host itself uses of the heap it kept (HEAP_KEPT):
		 * all in use but the pool and the kernel's memory. */
		struct mallinfo mi = mallinfo();
		size_t used = mi.uordblks - nx_pool_pages * GX_PAGE - ((size_t)KERNEL_MEM_MB << 20);

		if (used > peak_host_heap)
			peak_host_heap = used;
		host_log("gx: host heap: %lu MB in use (at most %lu MB), %lu MB free in it\n",
			 (unsigned long)(used >> 20), (unsigned long)(peak_host_heap >> 20),
			 (unsigned long)(mi.fordblks >> 20));
	}
}

/* Where one thread is: paused for the time it takes to read its registers. */
void nx_report_where(Handle handle, const char *what)
{
	ThreadContext ctx;
	const char *name = "";
	u64 fp;
	Result rc;

	if (R_FAILED(svcSetThreadActivity(handle, ThreadActivity_Paused)))
		return;
	rc = svcGetThreadContext3(&ctx, handle);
	svcSetThreadActivity(handle, ThreadActivity_Runnable);
	if (R_FAILED(rc))
		return;
	for (int i = 0; i < GX_MAX_THREADS; i++)
		if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread &&
		    gx_tp_tab[i].thread->host_id == handle)
			name = gx_tp_tab[i].thread->name;
	host_log(" thread %#x (%s%s%s)\n", handle, what, name[0] ? " " : "", name);
	nx_report_address("pc", ctx.pc.x);
	nx_report_address("lr", ctx.lr);
	/* Who called whom, as far as the frames of the stack tell. */
	fp = ctx.fp;
	for (int depth = 0; depth < 10; depth++) {
		MemoryInfo info;
		u32 page_info;
		u64 next, lr;

		if (!fp || (fp & 15) || R_FAILED(svcQueryMemory(&info, &page_info, fp)) ||
		    !(info.perm & Perm_R) || fp + 16 > info.addr + info.size)
			break;
		next = ((u64 *)fp)[0];
		lr = ((u64 *)fp)[1];
		if (!lr)
			break;
		nx_report_address("  from", lr);
		if (next <= fp)
			break;
		fp = next;
	}
}

/* Everything has stopped: where every thread is, for gx.map to give names to
 * the addresses in the host (they are counted from where gx is loaded). */
void nx_report_stuck(void)
{
	Handle self = threadGetCurHandle();

	host_log("gx: where the threads are (gx is loaded at %p):\n", _start);
	for (int i = 0; i < MAX_KNOWN; i++)
		if (nx_known[i].handle && nx_known[i].handle != self)
			nx_report_where(nx_known[i].handle, nx_known[i].what);
	host_log("gx: that was all of them\n");
	nx_sync_log();
}

/*
 * -p: where the processor goes. Every few milliseconds each guest thread that
 * is not in a syscall is paused for as long as it takes to read where it is;
 * every ten seconds the places seen most, by 4 KB page of code, go to the log.
 * Guest addresses are found in the "code of" lines gmem.c writes, the host's
 * in gx.map (counted from where gx is loaded).
 */
#define PROF_SLOTS 8192
static struct { uint64_t page; unsigned count; } prof[PROF_SLOTS];
static unsigned prof_samples, prof_in_syscall;

static int prof_in_host(uint64_t pc)
{
	return pc >= (uint64_t)_start && pc < (uint64_t)_start + (64UL << 20);
}

/* By page in the guest; in the host, by instruction, and who called it (an
 * address with its lowest bit set). */
static void prof_count(uint64_t pc)
{
	uint64_t page = prof_in_host(pc & ~1UL) ? pc : pc & ~0xfffUL;
	unsigned h = (unsigned)((page >> 12) * 2654435761u) % PROF_SLOTS;

	for (int i = 0; i < 64; i++, h = (h + 1) % PROF_SLOTS) {
		if (prof[h].page == page || !prof[h].page) {
			prof[h].page = page;
			prof[h].count++;
			return;
		}
	}
}

static void prof_sample(struct gx_thread *t)
{
	ThreadContext ctx;
	Result rc;

	if (!t || !t->host_id)
		return;
	if (t->nr >= 0) {
		prof_in_syscall++;
		return;
	}
	if (R_FAILED(svcSetThreadActivity((Handle)t->host_id, ThreadActivity_Paused)))
		return;
	rc = svcGetThreadContext3(&ctx, (Handle)t->host_id);
	svcSetThreadActivity((Handle)t->host_id, ThreadActivity_Runnable);
	if (R_SUCCEEDED(rc)) {
		prof_count(ctx.pc.x);
		if (prof_in_host(ctx.pc.x))
			prof_count(ctx.lr | 1);
		prof_samples++;
	}
}

static void prof_report(void)
{
	uint64_t self = (uint64_t)_start;

	host_log("gx: profile: %u samples in code, %u in syscalls; the busiest pages:\n",
		 prof_samples, prof_in_syscall);
	for (int n = 0; n < 30; n++) {
		int best = -1;

		for (int i = 0; i < PROF_SLOTS; i++)
			if (prof[i].count && (best < 0 || prof[i].count > prof[best].count))
				best = i;
		if (best < 0 || prof[best].count * 200 < prof_samples)
			break;
		if (prof_in_host(prof[best].page & ~1UL))
			host_log("  %5u  host %s+%#lx\n", prof[best].count,
				 (prof[best].page & 1) ? "called from " : "",
				 (unsigned long)((prof[best].page & ~1UL) - self));
		else if (prof[best].page & 1)
			host_log("  %5u  called from %#lx\n", prof[best].count,
				 (unsigned long)(prof[best].page & ~1UL));
		else
			host_log("  %5u  %#lx\n", prof[best].count, (unsigned long)prof[best].page);
		prof[best].count = 0;
	}
	memset(prof, 0, sizeof(prof));
	prof_samples = prof_in_syscall = 0;
}

void nx_profiler(void *arg)
{
	for (uint64_t next = host_now_ns() + 10000000000ULL;;) {
		svcSleepThread(3000000ULL);
		if (gx_main_thread)
			prof_sample(gx_main_thread);
		for (int i = 0; i < GX_MAX_THREADS; i++)
			if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread != gx_main_thread)
				prof_sample(gx_tp_tab[i].thread);
		if (host_now_ns() >= next) {
			prof_report();
			next += 10000000000ULL;
		}
	}
}

/* Every so often, says in the log where the guest's threads are and what the
 * process costs: a guest that hangs leaves nothing else to go by. Nothing
 * here may wait on the kernel or, for long, on the lock of the log: those
 * are what hangs. */
void nx_watchdog(void *arg)
{
	int told = 0;

	for (int seconds = 10;; seconds += 10) {
		int locked = 0;

		svcSleepThread(10000000000ULL);
		if (nx_finished)
			break;
		for (int i = 0; i < 300 && !(locked = mutexTryLock(&nx_print_lock)); i++)
			svcSleepThread(10000000ULL);
		if (locked) {
			mutexUnlock(&nx_print_lock);
		} else {
			/* Its holder is not coming back: without it then. */
			int stage = nx_print_stage;

			mutexInit(&nx_print_lock);
			nx_console_on = SCREEN_GIVEN;
			host_log("\ngx: a thread kept the log to itself for 3 s, at stage %d\n", stage);
			if (!told++)
				nx_report_stuck();
		}
		if (nx_profiling)
			host_log("gx: after %d s\n", seconds);
		nx_bury_threads();
		video_report();
		if (nx_profiling) {
			nx_report_libraries();
			gmem_report();
			host_log("gx: disk: %lu MB in %lu reads, %lu ms\n", (unsigned long)(nx_disk_read_bytes >> 20), (unsigned long)nx_disk_reads,
				 (unsigned long)(nx_disk_read_ns / 1000000));
			nx_report_kernel_use();
			host_log("gx: host threads: %d\n", nx_count_threads() + 1);   /* and this one */
			gx_report_threads();
			gx_report_syscall_cost();
		}
		nx_say_load();
		if (nx_kernel_asked) {
			host_log("gx: the kernel has not answered for 10 s\n");
			if (!told++)
				nx_report_stuck();
		} else {
			nx_kernel_asked = 1;
		}
		nx_sync_log();
	}
}
