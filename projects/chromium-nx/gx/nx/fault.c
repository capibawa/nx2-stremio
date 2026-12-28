/* Changed in December 2026 to run Stremio on the Switch 2. */
/* fault.c - faults: those that pass, those the guest is told of, and what the log gets of the rest. */
#include <stdlib.h>
#include <string.h>
#include "nx.h"

alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

void nx_report_address(const char *label, uint64_t addr)
{
	uint64_t base = 0;
	int kind = gmem_describe(addr, &base);

	if (kind == 2)
		host_log("  %s %#lx (image at %#lx, offset %#lx)\n", label, (unsigned long)addr,
			 (unsigned long)base, (unsigned long)(addr - base));
	else
		host_log("  %s %#lx (%s)\n", label, (unsigned long)addr,
			 kind ? "guest memory" : "host");
}

/* Runs on the faulting thread, which never leaves: the screen and the log
 * stay readable until + is pressed. */
/* Called by the exception entry (nx/exception.S) for memory that refused a
 * jump or an access, on the stack of the thread it happened to: returns
 * whether the thread is to try again. */
/*
 * A fault in memory the guest may use as it did, which the kernel had out of
 * the way for a moment: another thread was mapping it or memory next to it
 * again (memory that turns from data to code is unmapped and mapped back, and
 * when the kernel changes how a range is mapped it may first take away the
 * whole larger block around it, as the processor requires). Seen on hardware
 * as a crash at a page the kernel then said was executable, once in code just
 * compiled and once in the program's own. The thread waits for the page to be
 * back and tries again; a fault that keeps coming back at the same place is a
 * real one.
 */
static __thread u64 last_transient_addr;
static __thread int transient_count;

static int transient_fault(u64 addr, int exec)
{
	int state = gmem_page_state(addr);

	/* In use and there for the guest, with what the access needs. */
	if (state < 0 || (state & 0xc0) != 0xc0 || !(state & (exec ? GX_PROT_EXEC : GX_PROT_READ)))
		return 0;
	if (addr == last_transient_addr && ++transient_count > 20)
		return 0;
	if (addr != last_transient_addr) {
		last_transient_addr = addr;
		transient_count = 1;
	}
	for (int i = 0; i < 200; i++) {
		MemoryInfo info = { 0 };
		u32 page_info;

		if (R_SUCCEEDED(svcQueryMemory(&info, &page_info, addr)) &&
		    (info.perm & (exec ? Perm_X : Perm_R)))
			return 1;
		svcSleepThread(100000ULL);
	}
	return 0;
}

int gx_nx_fault(u64 addr, int exec)
{
	static int said, said_transient;
	int fixed = gmem_fault(addr, exec);

	if (!fixed && transient_fault(addr, exec)) {
		if (said_transient < 8 && __atomic_fetch_add(&said_transient, 1, __ATOMIC_SEQ_CST) < 8)
			host_log("gx: a %s at %#lx found the page being mapped again; tried again\n",
				 exec ? "jump" : "read or write", (unsigned long)addr);
		return 1;
	}

	/* The first ones, to tell in the log how far this got. */
	if (fixed && said < 4 && __atomic_fetch_add(&said, 1, __ATOMIC_SEQ_CST) < 4) {
		host_log("gx: compiled code: %s at %#lx\n", exec ? "a jump" : "a write",
			 (unsigned long)addr);
		nx_sync_log();
	}
	return fixed;
}

void __libnx_exception_handler(ThreadExceptionDump *ctx)
{
	static int reported;

	/* The first few: one fault can hide another that came after it. */
	if (__atomic_fetch_add(&reported, 1, __ATOMIC_SEQ_CST) < 3) {
		/* The thread may have died holding the lock; do without it then. */
		if (!mutexTryLock(&nx_print_lock))
			mutexInit(&nx_print_lock);
		else
			mutexUnlock(&nx_print_lock);
		host_log("\ngx: fault, exception %#x%s\n", ctx->error_desc,
			 gmem_describe(ctx->pc.x, &(uint64_t){ 0 }) ? "" : " in the host");
		/* For addresses in the host: gx.map has them from this base. */
		host_log("  gx is loaded at %p\n", _start);
		nx_report_address("pc ", ctx->pc.x);
		nx_report_address("lr ", ctx->lr.x);
		host_log("  far %#lx\n  sp  %#lx\n  esr %#x (tried %d times at this address)\n",
			 (unsigned long)ctx->far.x, (unsigned long)ctx->sp.x, ctx->esr,
			 ctx->far.x == last_transient_addr ? transient_count : 0);
		{
			/* What the guest's memory and the kernel each say of the
			 * page: a fault in memory that is writable and executable
			 * by turns should have been turned around. */
			MemoryInfo info = { 0 };
			u32 page_info;

			svcQueryMemory(&info, &page_info, ctx->far.x);
			host_log("  page state %#x; for the kernel, type %#x, permission %#x, %#lx+%#lx\n",
				 gmem_page_state(ctx->far.x), info.type, info.perm,
				 (unsigned long)info.addr, (unsigned long)info.size);
		}
		for (int i = 0; i < 9; i++)
			host_log("  x%d  %#lx\n", i, (unsigned long)ctx->cpu_gprs[i].x);
		{
			/* Whose thread: a guest's (its name), or the host's own
			 * (the kernel's, the disk's, the display's...). */
			Handle me = threadGetCurHandle();
			const char *name = "the host's";
			Thread *self_thread = threadGetSelf();

			for (int i = 0; i < GX_MAX_THREADS; i++)
				if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread &&
				    gx_tp_tab[i].thread->host_id == me)
					name = gx_tp_tab[i].thread->name;
			for (int i = 0; i < MAX_KNOWN; i++)
				if (nx_known[i].handle == me && name[0] == 't')
					name = nx_known[i].what;
			if (self_thread)
				host_log("  stack %p+%#lx\n", self_thread->stack_mirror,
					 (unsigned long)self_thread->stack_sz);
			uint64_t fp = ctx->fp.x;

			host_log("  thread %#x (%s); called from:", me, name);
			/* The frames, as far as they look like frames: offsets
			 * in gx.map for the host's code. */
			for (int i = 0; i < 8 && fp && !(fp & 7) && fp - ctx->sp.x < (1UL << 20); i++) {
				uint64_t lr = ((uint64_t *)fp)[1];

				host_log(" %#lx", (unsigned long)(lr - (uint64_t)_start));
				fp = ((uint64_t *)fp)[0];
			}
			host_log("\n");
		}
		host_log("Press + to quit.\n");
		nx_sync_log();
		nx_finished = 1;
		nx_crashed = 1;
	}
	for (;;)
		svcSleepThread(1000000000ULL);
}
