/*
 * memory.c - guest memory. Horizon has no mmap: the only way to put memory at an
 * address of our choosing, and the only memory that can be made executable, is
 * "code memory", an alias of heap pages (svcMapProcessCodeMemory). So the arena
 * is a reserved range of addresses, and committing pages maps pages of a pool
 * taken from the heap. Protections follow the kernel's rules:
 *   - never writable and executable at once;
 *   - a page stays "code" (None, R or RX at will) until it is made writable,
 *     which turns it into "data" (None, R or RW at will) for good;
 *   - a data page becomes code again only by unmapping and remapping it,
 *     which keeps its contents but leaves a short window without the page.
 */
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"

/* Left to malloc for stacks (a megabyte a thread, eighty threads), libnx, the
 * GPU driver and the video decoder, whose pictures are here too: with 256 MB a
 * third 1080p video in a row left no stack for a new thread, at 300
 * shaders failed, and with several video decoders open (60 MB each) the host
 * went to 470 MB and lost the GPU at 448. Less when the homebrew runs as an applet and the whole heap is a few
 * hundred megabytes. */
#define HEAP_KEPT (512UL << 20)
#define HEAP_KEPT_SMALL (48UL << 20)
#define POOL_WORTH_IT (192UL << 20)
#define POOL_MAX ((2048UL - 16) << 20)   /* see host_reserve() */

static Mutex mem_lock;

#define PG_MAPPED 0x80
#define PG_DATA 0x40   /* was made writable: no longer "code" for the kernel */
/* The protection the kernel has for the page, which it wants uniform over
 * the range of a call; a page just mapped has one of its own. */
#define PG_PERM 0x07
enum { P_FRESH, P_NONE, P_R, P_RW, P_RX };

static uint8_t *arena;
static size_t shared_budget;   /* what __libnx_initheap() left out of the heap */
/* What is known of each arena page, in leaves made as the arena fills: it is
 * tens of gigabytes of addresses, nearly all of them never used. */
#define LEAF_PAGES 1024
struct leaf {
	uint32_t src[LEAF_PAGES];      /* pool page behind each arena page */
	uint8_t flags[LEAF_PAGES];
};
static struct leaf **leaves;

static uint8_t flags_at(size_t p)
{
	struct leaf *l = leaves[p / LEAF_PAGES];

	return l ? l->flags[p % LEAF_PAGES] : 0;
}

static uint32_t src_at(size_t p)
{
	struct leaf *l = leaves[p / LEAF_PAGES];

	return l ? l->src[p % LEAF_PAGES] : 0;
}

static void set_flags(size_t p, size_t n, uint8_t flags)
{
	for (; n; p++, n--)
		if (leaves[p / LEAF_PAGES])
			leaves[p / LEAF_PAGES]->flags[p % LEAF_PAGES] = flags;
}

static int set_page(size_t p, uint32_t src, uint8_t flags)
{
	struct leaf **l = &leaves[p / LEAF_PAGES];

	if (!*l && !(*l = calloc(1, sizeof(**l))))
		return -1;
	(*l)->src[p % LEAF_PAGES] = src;
	(*l)->flags[p % LEAF_PAGES] = flags;
	return 0;
}
static uint8_t *pool, *pool_used;
size_t nx_pool_pages, nx_pool_free;
static size_t pool_hint;
static Handle self;

/*
 * The code mapping syscalls. On the Switch 2, homebrew runs in a game's
 * process, whose policy has none of them (kaiHEN's JIT.md); kaiHEN's RO, as
 * it is, maps code for it: read and execute, from pages of its heap, at an
 * address it chooses (its JIT commands, which libounce's Jit API uses). The
 * session is the one hbloader hands every NRO, as its "ldr:ro" service
 * override. The rest of the guest's memory is made otherwise: see "the
 * Switch 2's guest memory" below.
 */
enum { RO_MAP_JIT_CODE = 65010, RO_UNMAP_JIT_CODE = 65011, RO_RELEASE_JIT_CODE = 65012 };
static Service ro;

static int ro_open(void)
{
	Handle session = smGetServiceOverride(smEncodeName("ldr:ro"));

	if (session == INVALID_HANDLE) {
		host_log("gx: no ldr:ro session from the Homebrew loader: start it from hbmenu\n");
		return -1;
	}
	serviceCreate(&ro, session);
	ro.own_handle = 0;   /* hbloader's: never closed here */
	return 0;
}

static Result ro_call3(u32 cmd, u64 a, u64 b, u64 c)
{
	const struct {
		u64 pid_placeholder, a, b, c;
	} in = { 0, a, b, c };

	return serviceDispatchIn(&ro, cmd, in, .in_send_pid = true);
}

/*
 * Where the arena goes. The address space of the process is 512 GB with a
 * Homebrew Loader that asks for 39 bits (64 GB otherwise), but the kernel puts
 * the regions it keeps for the heap, the stacks and its aliases anywhere in
 * it, and things are mapped here and there: no single free run is sure to be
 * large enough for a program like this. So the arena is a window of the
 * address space, the one with the most free addresses in it, and what is not
 * free in the window is reported to the core as holes.
 */
#define MAX_SPANS 64
#define SPAN_MARGIN (16UL << 20)   /* left free around what others mapped */
#define SPAN_MIN (256UL << 20)

static struct span {
	u64 start, end;
} spans[MAX_SPANS];                /* the free runs of the window, in order */
static int span_count;
static u64 window_start, window_end;

/* Lists the free runs of the address space where code memory may go. */
static __attribute__((unused)) void find_spans(void)
{
	enum { ALIAS, HEAP, STACK, ASLR, REGIONS };
	static const InfoType types[REGIONS][2] = {
		{ InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
		{ InfoType_HeapRegionAddress, InfoType_HeapRegionSize },
		{ InfoType_StackRegionAddress, InfoType_StackRegionSize },
		{ InfoType_AslrRegionAddress, InfoType_AslrRegionSize },
	};
	u64 start[REGIONS] = { 0 }, len[REGIONS] = { 0 };
	u64 addr, end;

	for (int i = 0; i < REGIONS; i++) {
		svcGetInfo(&start[i], types[i][0], CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&len[i], types[i][1], CUR_PROCESS_HANDLE, 0);
	}
	addr = start[ASLR];
	end = start[ASLR] + len[ASLR];
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;
		u64 from, to;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		from = addr;
		to = info.addr + info.size < end ? info.addr + info.size : end;
		addr = info.addr + info.size;
		if (info.type != MemType_Unmapped)
			continue;
		/* The free block, cut at each region it runs into. */
		while (from < to) {
			u64 stop = to, next = to, lo, hi;

			for (int i = 0; i < ASLR; i++) {
				if (from >= start[i] && from < start[i] + len[i]) {
					stop = from;              /* inside one: skip it */
					next = start[i] + len[i];
				} else if (start[i] > from && start[i] < stop) {
					stop = start[i];
					next = start[i] + len[i];
				}
			}
			lo = (from + SPAN_MARGIN + 0x1fffff) & ~0x1fffffUL;
			hi = stop > SPAN_MARGIN ? (stop - SPAN_MARGIN) & ~0x1fffffUL : 0;
			if (hi > lo && hi - lo >= SPAN_MIN && span_count < MAX_SPANS) {
				spans[span_count].start = lo;
				spans[span_count].end = hi;
				span_count++;
			}
			from = next > from ? next : to;
		}
	}
}

/* Keeps the window of at most len bytes with the most free addresses. */
static __attribute__((unused)) void choose_window(u64 len)
{
	u64 best = 0, best_start = 0, total = 0;
	int kept = 0;

	for (int i = 0; i < span_count; i++) {
		u64 free_bytes = 0;

		for (int k = i; k < span_count && spans[k].start < spans[i].start + len; k++)
			free_bytes += (spans[k].end < spans[i].start + len ? spans[k].end
									   : spans[i].start + len) -
				      spans[k].start;
		if (free_bytes > best) {
			best = free_bytes;
			best_start = spans[i].start;
		}
	}
	window_start = best_start;
	window_end = best_start;
	for (int i = 0; i < span_count; i++) {
		if (spans[i].start < best_start || spans[i].start >= best_start + len)
			continue;
		spans[kept] = spans[i];
		if (spans[kept].end > best_start + len)
			spans[kept].end = best_start + len;
		window_end = spans[kept].end;
		total += spans[kept].end - spans[kept].start;
		kept++;
	}
	span_count = kept;
	host_log("gx: %lu GB of addresses free in %d runs, between %#lx and %#lx\n",
		 (unsigned long)(total >> 30), span_count, (unsigned long)window_start,
		 (unsigned long)window_end);
	/* Each: a guest wants some large ones in one piece (the heaps of
	 * V8, which Node.js runs on, are gigabytes, aligned). */
	for (int i = 0; i < span_count; i++)
		host_log("gx:   run %d: %#lx, %lu MB\n", i, (unsigned long)spans[i].start,
			 (unsigned long)((spans[i].end - spans[i].start) >> 20));
}

/* The holes are what lies between the free runs of the window. */
int host_reserved_hole(int index, void **addr, size_t *len)
{
	if (index + 1 >= span_count)
		return 0;
	*addr = (void *)spans[index].end;
	*len = spans[index + 1].start - spans[index].end;
	return 1;
}

static size_t page_of(void *addr) { return ((uint8_t *)addr - arena) / GX_PAGE; }

/* Finds free pool pages, n at most and in one piece. Large pieces come from
 * the top of the pool, at places that are multiples of their usual size, and
 * small ones from the bottom: memory that is given back in pieces of every
 * size otherwise leaves the pool, and with it the heap it is made of, cut
 * into thousands of runs the kernel keeps a record of each. */
#define POOL_LARGE 64   /* pages: the unit data is committed by (gmem.c) */

static size_t pool_take(size_t n, size_t *first)
{
	if (n >= POOL_LARGE && n <= nx_pool_pages) {
		/* All of it in one run, the highest there is; in pieces as for
		 * small ones if the pool has no such run left. */
		for (size_t p = (nx_pool_pages - n) & ~(size_t)(POOL_LARGE - 1);; p -= POOL_LARGE) {
			if (!pool_used[p] && !pool_used[p + n - 1] && !memchr(&pool_used[p], 1, n)) {
				memset(&pool_used[p], 1, n);
				nx_pool_free -= n;
				*first = p;
				return n;
			}
			if (p < POOL_LARGE)
				break;
		}
	}
	/* A small piece: the lowest run that holds all of it. Taking whatever
	 * came first, a page here and three there, made one mapping of every
	 * crumb: a program had 1300 of them after a while, two records each. */
	while (pool_hint < nx_pool_pages && pool_used[pool_hint])
		pool_hint++;
	for (size_t p = pool_hint; p + n <= nx_pool_pages;) {
		const uint8_t *used = memchr(&pool_used[p], 1, n);

		if (!used) {
			memset(&pool_used[p], 1, n);
			nx_pool_free -= n;
			*first = p;
			return n;
		}
		/* On to the next free page after what is in the way. */
		p = used - pool_used + 1;
		while (p < nx_pool_pages && pool_used[p])
			p++;
	}
	/* No such run: in pieces, lowest first. */
	for (size_t p = pool_hint; p < nx_pool_pages; p++) {
		size_t run = 0;

		if (pool_used[p])
			continue;
		while (run < n && p + run < nx_pool_pages && !pool_used[p + run])
			run++;
		memset(&pool_used[p], 1, run);
		nx_pool_free -= run;
		*first = p;
		return run;
	}
	return 0;
}

static void pool_give(size_t first, size_t n)
{
	memset(&pool_used[first], 0, n);
	nx_pool_free += n;
	if (first < pool_hint)
		pool_hint = first;
}

/* The pages from p on that share flags and are backed by consecutive pool
 * pages, n at most: what one call to the kernel can cover. */
static size_t run_of(size_t p, size_t n)
{
	size_t run = 1;

	while (run < n && flags_at(p + run) == flags_at(p) &&
	       src_at(p + run) == src_at(p) + run)
		run++;
	return run;
}

/* The kernel's records of this process, as last counted (nx_report_kernel_use()).
 * Past about ten thousand, the kernel stops serving the process: it cannot
 * even be told so, the calls to the SD card being the first to fail. Refusing
 * memory before that at least ends in a message. */
static volatile unsigned long kernel_blocks;
#define KERNEL_BLOCKS_MAX 8500



struct kernel_use nx_count_kernel_use(void)
{
	struct kernel_use use = { 0 };
	u64 addr = 0, end = 0, size = 0;

	svcGetInfo(&addr, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&size, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0);
	end = addr + size;
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		addr = info.addr + info.size;
		if (info.type == MemType_Unmapped || info.type == MemType_Reserved)
			continue;
		use.blocks++;
		if (info.type == MemType_ModuleCodeStatic || info.type == MemType_ModuleCodeMutable) {
			use.code++;
			use.sizes[info.size <= 0x4000 ? 0 : info.size <= 0x40000 ? 1 : info.size <= 0x200000 ? 2 : 3]++;
			use.perms[(info.perm & Perm_X) ? 3 : (info.perm & Perm_W) ? 2 : (info.perm & Perm_R) ? 1 : 0]++;
		} else if (info.type == MemType_SharedMem)
			use.shared++;
		else if (info.type == MemType_Heap)
			use.heap++;
	}
	kernel_blocks = use.blocks;
	return use;
}

/* Whether the records are running out. Between counts kernel_blocks only goes
 * up, with every piece committed, also when it was soon given back: thousands
 * a second while a list scrolls. So they are counted before saying so. */
static int records_short(void)
{
	static int said;

	if (kernel_blocks <= KERNEL_BLOCKS_MAX || nx_count_kernel_use().blocks <= KERNEL_BLOCKS_MAX)
		return 0;
	if (!said++)
		host_log("gx: the kernel is short of memory records (%lu): no more memory "
			 "for the guest\n", kernel_blocks);
	return 1;
}

/* ---------- the Switch 2's guest memory ----------
 *
 * With kaiHEN as it is, without the code mapping syscalls (see above), from
 * what a game's process may do:
 * - Data (the guest's anonymous memory: nearly all of it) is in the alias
 *   region, 128 GB: svcMapPhysicalMemory puts fresh memory at an address of
 *   ours, read and write, and svcSetMemoryPermission makes it read-only or
 *   inaccessible. The memory is what the process has not claimed: the heap
 *   is made small for it (__libnx_initheap()).
 * - Images (the files mapped with their code: programs and libraries, whose
 *   code and data must be next to each other) are in part of the stack
 *   region, 2 GB, its rest left to the threads' stacks, out of a pool of the
 *   heap: their data by svcMapMemory (read and write; that memory takes no
 *   other protection, and is left writable when made read-only), their code
 *   by RO's MapJitCode (read and execute). Data becomes code by being
 *   unmapped and mapped as code from the same pages of the pool, which keep
 *   what was written.
 * Code anywhere else, and memory that is writable and executable by turns,
 * cannot be: programs run without their compilers (DEFAULT_COMMAND).
 */
#define DATA_WINDOW (32UL << 30)      /* of the alias region, at most: every page of it is looked at */
#define IMAGE_WINDOW (1280UL << 20)   /* of the stack region, at most */
#define STACKS_LEFT (640UL << 20)     /* of it, for the threads' stacks */
#define IMAGE_POOL (768UL << 20)      /* of the heap, behind the images */
#define PHYSICAL_LOW (768UL << 20)    /* memory left that is short */

static u64 alias_lo, alias_hi, image_lo, image_hi;

static int in_alias(u64 addr, u64 len)
{
	return addr >= alias_lo && addr < alias_hi && len <= alias_hi - addr;
}

static u64 arena_addr(size_t p) { return (u64)(arena + p * GX_PAGE); }
static u64 pool_addr(size_t src) { return (u64)(pool + (u64)src * GX_PAGE); }

static u32 kernel_perm(int prot)
{
	return (prot & GX_PROT_WRITE) ? Perm_Rw : (prot & GX_PROT_READ) ? Perm_R : Perm_None;
}

/* What RO mapped as code for us: it unmaps a mapping only whole. At most 512
 * (RO's own limit for a session). */
#define MAX_JIT 512
static struct {
	size_t p, n, src;
} jit[MAX_JIT];
static int jit_count, jit_peak;

static Result jit_map(size_t p, size_t n, size_t src)
{
	Result rc;

	if (jit_count >= MAX_JIT)
		return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
	rc = ro_call3(RO_MAP_JIT_CODE, arena_addr(p), pool_addr(src), n * GX_PAGE);
	if (R_SUCCEEDED(rc)) {
		jit[jit_count].p = p;
		jit[jit_count].n = n;
		jit[jit_count].src = src;
		if (++jit_count > jit_peak)
			jit_peak = jit_count;
		armICacheInvalidate((void *)arena_addr(p), n * GX_PAGE);
	}
	return rc;
}

/* Unmaps the code of [p, p + n): the mappings that touch it, and what of them
 * is outside is mapped again. */
static Result jit_unmap(size_t p, size_t n)
{
	for (int i = 0; i < jit_count;) {
		size_t ep = jit[i].p, en = jit[i].n, es = jit[i].src;
		Result rc;

		if (ep + en <= p || p + n <= ep) {
			i++;
			continue;
		}
		rc = ro_call3(RO_UNMAP_JIT_CODE, arena_addr(ep), pool_addr(es), en * GX_PAGE);
		if (R_FAILED(rc))
			return rc;
		jit[i] = jit[--jit_count];
		if (ep < p && R_FAILED(rc = jit_map(ep, p - ep, es)))
			return rc;
		if (ep + en > p + n && R_FAILED(rc = jit_map(p + n, ep + en - (p + n), es + (p + n - ep))))
			return rc;
	}
	return 0;
}

/* ... the images: in the stack region, from the pool. */
static int image_unmap(size_t p, size_t n)
{
	while (n) {
		size_t run;
		Result rc;

		if (!(flags_at(p) & PG_MAPPED)) {
			p++;
			n--;
			continue;
		}
		run = run_of(p, n);
		rc = (flags_at(p) & PG_DATA) ? svcUnmapMemory((void *)arena_addr(p), (void *)pool_addr(src_at(p)),
							      run * GX_PAGE)
					     : jit_unmap(p, run);
		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", (void *)arena_addr(p), rc);
			return -1;
		}
		pool_give(src_at(p), run);
		set_flags(p, run, 0);
		p += run;
		n -= run;
	}
	return 0;
}

static int image_protect(size_t p, size_t n, int prot)
{
	int exec = prot & GX_PROT_EXEC;

	if (exec && (prot & GX_PROT_WRITE))
		return -1;
	while (n) {
		size_t run;
		u64 addr = arena_addr(p), len;
		Result rc = 0;

		if (!(flags_at(p) & PG_MAPPED))
			return -1;
		run = run_of(p, n);
		len = run * GX_PAGE;
		if (exec && (flags_at(p) & PG_DATA)) {
			/* Data to code: what was written goes to memory first. */
			armDCacheFlush((void *)addr, len);
			rc = svcUnmapMemory((void *)addr, (void *)pool_addr(src_at(p)), len);
			if (R_SUCCEEDED(rc))
				rc = jit_map(p, run, src_at(p));
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | P_RX);
		} else if (!exec && !(flags_at(p) & PG_DATA)) {
			/* Code to data. */
			rc = jit_unmap(p, run);
			if (R_SUCCEEDED(rc))
				rc = svcMapMemory((void *)addr, (void *)pool_addr(src_at(p)), len);
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | PG_DATA | P_RW);
		}
		/* Otherwise as it is: data read and write, code read and execute. */
		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, (void *)addr,
				 (unsigned long)len, rc);
			return -1;
		}
		p += run;
		n -= run;
	}
	return 0;
}

static int image_commit(void *addr, size_t len, int prot)
{
	size_t first = page_of(addr), n = len / GX_PAGE, done = 0;
	int exec = prot & GX_PROT_EXEC;

	if (n > nx_pool_free) {
		nx_ran_out = 1;
		host_log("gx: out of memory for programs and libraries (%lu KB asked, %lu KB left)\n",
			 (unsigned long)(len >> 10), (unsigned long)(nx_pool_free * 4));
		return -1;
	}
	if (exec && (prot & GX_PROT_WRITE))
		return -1;
	while (done < n) {
		size_t src = 0, run = pool_take(n - done, &src);
		Result rc;

		if (!run)
			break;
		/* The pool is ordinary memory until it is mapped: zero it here. */
		memset(pool + src * GX_PAGE, 0, run * GX_PAGE);
		if (exec) {
			armDCacheFlush(pool + src * GX_PAGE, run * GX_PAGE);
			rc = jit_map(first + done, run, src);
		} else {
			rc = svcMapMemory((uint8_t *)addr + done * GX_PAGE, pool + src * GX_PAGE, run * GX_PAGE);
		}
		if (R_FAILED(rc)) {
			host_log("gx: map of %p failed (%#x): %lu KB as %s\n", (uint8_t *)addr + done * GX_PAGE, rc,
				 (unsigned long)(run * 4), exec ? "code" : "data");
			pool_give(src, run);
			break;
		}
		for (size_t i = 0; i < run; i++)
			set_page(first + done + i, src + i, PG_MAPPED | (exec ? P_RX : PG_DATA | P_RW));
		kernel_blocks += 2;
		done += run;
	}
	if (done < n) {
		image_unmap(first, done);
		return -1;
	}
	return 0;
}

/* ... the data: in the alias region, fresh memory. */
static int data_commit(void *addr, size_t len, int prot)
{
	Result rc;

	if (prot & GX_PROT_EXEC) {
		static int said;

		if (!said++)
			host_log("gx: code asked for among data at %p: there is none outside the images here\n", addr);
		return -1;
	}
	rc = svcMapPhysicalMemory(addr, len);
	if (R_FAILED(rc)) {
		u64 total = 0, used = 0;

		svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		nx_ran_out = 1;
		host_log("gx: out of guest memory (%#x): %lu KB asked, %lu MB left\n", rc,
			 (unsigned long)(len >> 10), (unsigned long)((total - used) >> 20));
		return -1;
	}
	/* The kernel does not clear it: pages let go of come back with what was in
	 * them, and programs count on zeroes. Looking at the ends of the block
	 * only, some went by unseen and the program crashed, now and then. */
	memset(addr, 0, len);
	if (kernel_perm(prot) != Perm_Rw &&
	    R_FAILED(rc = svcSetMemoryPermission(addr, len, kernel_perm(prot)))) {
		host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, addr, (unsigned long)len, rc);
		svcUnmapPhysicalMemory(addr, len);
		return -1;
	}
	kernel_blocks += 1;
	return 0;
}

void host_arena_window(int kind, uint64_t *start, uint64_t *end)
{
	*start = kind == GX_ARENA_IMAGES ? image_lo : alias_lo;
	*end = kind == GX_ARENA_IMAGES ? image_hi : alias_hi;
}

/* The largest free run of [start, start + size), 2 MB aligned, less margin at
 * each end; its length, 0 if none. All that is free, in any run, in total. */
static u64 largest_free(u64 start, u64 size, u64 margin, u64 *out, u64 *total)
{
	u64 addr = start, end = start + size, best = 0;

	*total = 0;
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		if (info.type == MemType_Unmapped) {
			u64 lo = ((info.addr < start ? start : info.addr) + margin + 0x1fffff) & ~0x1fffffUL;
			u64 hi_end = info.addr + info.size < end ? info.addr + info.size : end;
			u64 hi = hi_end > margin ? (hi_end - margin) & ~0x1fffffUL : 0;

			*total += hi > lo ? hi - lo : 0;
			if (hi > lo && hi - lo > best) {
				best = hi - lo;
				*out = lo;
			}
		}
		addr = info.addr + info.size;
	}
	return best;
}

/* Memory below 4 GB for the guest: heap pages that RO maps there too, as data
 * of an image. What a process may map itself goes in the alias and stack
 * regions, which are at random in 512 GB; RO maps anywhere that is free. */
void *host_low_reserve(size_t *len)
{
	u64 aslr = 0, at = 0, free_run, total;
	KaihenJitImageRange range = { .size = LOW_SIZE, .permission = Perm_Rw };
	void *source;
	Result rc;

	svcGetInfo(&aslr, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0);
	virtmemLock();
	free_run = aslr < (1UL << 32) ? largest_free(aslr, (1UL << 32) - aslr, 0x200000, &at, &total) : 0;
	host_log("gx: addresses start at %#lx; largest free run below 4 GB: %lu MB at %#lx\n",
		 (unsigned long)aslr, (unsigned long)(free_run >> 20), (unsigned long)at);
	if (free_run < LOW_SIZE) {
		virtmemUnlock();
		host_log("gx: no room below 4 GB for the runtime's objects (%lu MB needed)\n", LOW_SIZE >> 20);
		return NULL;
	}
	source = memalign(0x200000, LOW_SIZE);
	if (!source) {
		virtmemUnlock();
		host_log("gx: no memory for the runtime's objects (%lu MB)\n", LOW_SIZE >> 20);
		return NULL;
	}
	virtmemAddReservation((void *)at, LOW_SIZE);
	virtmemUnlock();
	rc = kaihenMapJitImage((void *)at, source, LOW_SIZE, &range, 1);
	if (R_FAILED(rc)) {
		host_log("gx: kaiHEN refused to map %lu MB at %#lx (%#x)\n", LOW_SIZE >> 20,
			 (unsigned long)at, rc);
		return NULL;
	}
	*len = LOW_SIZE;
	return (void *)at;
}

/* The window of the images in the stack region, taken before any thread is
 * made (main()): libnx puts each thread's stack anywhere in that region, and
 * after dozens of them no run of a gigabyte was left (seen). libnx keeps
 * clear of it after. What there is before is anywhere too, so the largest run
 * varies from one start to the next (926 MB seen): it is taken whole when the
 * others are room enough for the stacks. */
static u64 images_run, stacks_free;   /* the largest run, and all; for the log */

void nx_images_reserve(void)
{
	u64 stack = 0, stack_size = 0, size;

	if (image_hi)
		return;
	svcGetInfo(&stack, InfoType_StackRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&stack_size, InfoType_StackRegionSize, CUR_PROCESS_HANDLE, 0);
	images_run = largest_free(stack, stack_size, 0, &image_lo, &stacks_free);
	size = stacks_free > STACKS_LEFT ? stacks_free - STACKS_LEFT : 0;
	if (size > images_run)
		size = images_run;
	if (size > IMAGE_WINDOW)
		size = IMAGE_WINDOW;
	if (size < (256UL << 20))
		return;
	image_hi = image_lo + size;
	virtmemLock();
	virtmemAddReservation((void *)image_lo, size);
	virtmemUnlock();
}

void *host_reserve(size_t *len)
{
	u64 alias = 0, alias_size = 0, run, total, size;

	if (ro_open())
		return NULL;
	svcGetInfo(&alias, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&alias_size, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
	nx_images_reserve();
	run = largest_free(alias, alias_size, SPAN_MARGIN, &alias_lo, &total);
	alias_hi = alias_lo + (run < DATA_WINDOW ? run : DATA_WINDOW);
	if (!image_hi || run < (4UL << 30)) {
		host_log("gx: no room for the guest: %lu MB of the stack region free, %lu MB of it in one run "
			 "(%lu MB are kept for the threads' stacks), %lu MB of the alias region\n",
			 (unsigned long)(stacks_free >> 20), (unsigned long)(images_run >> 20),
			 (unsigned long)(STACKS_LEFT >> 20),
			 (unsigned long)(run >> 20));
		return NULL;
	}
	/* The window: both, and what is between them is a hole. */
	span_count = 2;
	spans[image_lo < alias_lo ? 0 : 1] = (struct span){ image_lo, image_hi };
	spans[image_lo < alias_lo ? 1 : 0] = (struct span){ alias_lo, alias_hi };
	window_start = spans[0].start;
	window_end = spans[1].end;
	if (window_end - window_start > *len) {
		host_log("gx: the stack and alias regions are %lu GB apart, more than the arena's %lu GB\n",
			 (unsigned long)((window_end - window_start) >> 30), (unsigned long)(*len >> 30));
		return NULL;
	}
	virtmemLock();
	virtmemAddReservation((void *)alias_lo, alias_hi - alias_lo);
	virtmemUnlock();
	arena = (uint8_t *)window_start;
	*len = window_end - window_start;
	leaves = calloc(*len / GX_PAGE / LEAF_PAGES + 1, sizeof(*leaves));

	/* The pool behind the images. */
	for (size = IMAGE_POOL; size >= (256UL << 20) && !pool; size -= 64UL << 20)
		pool = memalign(GX_PAGE, size);
	if (pool)
		size += 64UL << 20;   /* the loop went one step past it */
	if (!leaves || !pool) {
		host_log("gx: not enough memory for programs and libraries\n");
		return NULL;
	}
	nx_pool_pages = nx_pool_free = size / GX_PAGE;
	pool_used = calloc(nx_pool_pages, 1);
	if (!pool_used)
		return NULL;
	self = envGetOwnProcessHandle();
	{
		extern char *fake_heap_start, *fake_heap_end;
		u64 total = 0, used = 0;

		svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		host_log("gx: data at %#lx, %lu GB of addresses, %lu MB of memory; programs and libraries "
			 "at %#lx, %lu MB of addresses of %lu MB free, %lu MB of memory; heap %lu MB\n",
			 (unsigned long)alias_lo, (unsigned long)((alias_hi - alias_lo) >> 30),
			 (unsigned long)((total - used) >> 20), (unsigned long)image_lo,
			 (unsigned long)((image_hi - image_lo) >> 20), (unsigned long)(stacks_free >> 20),
			 (unsigned long)(size >> 20), (unsigned long)((fake_heap_end - fake_heap_start) >> 20));
	}
	return arena;
}

int host_commit(void *addr, size_t len, int prot)
{
	int ret;

	if (records_short())
		return -1;
	mutexLock(&mem_lock);
	ret = in_alias((u64)addr, len) ? data_commit(addr, len, prot) : image_commit(addr, len, prot);
	mutexUnlock(&mem_lock);
	return ret;
}

int host_protect(void *addr, size_t len, int prot)
{
	int ret = 0;

	mutexLock(&mem_lock);
	if (in_alias((u64)addr, len)) {
		Result rc = (prot & GX_PROT_EXEC) ? MAKERESULT(Module_Libnx, LibnxError_BadInput)
						  : svcSetMemoryPermission(addr, len, kernel_perm(prot));

		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, addr, (unsigned long)len, rc);
			ret = -1;
		}
	} else {
		ret = image_protect(page_of(addr), len / GX_PAGE, prot);
	}
	mutexUnlock(&mem_lock);
	return ret;
}

/* Short: little memory left that the process has not claimed, or a pool of
 * images nearly full. */
int host_memory_low(void)
{
	u64 total = 0, used = 0;

	svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
	return total - used < PHYSICAL_LOW || nx_pool_free < nx_pool_pages / 8;
}

int host_decommit(void *addr, size_t len)
{
	int ret = 0;

	mutexLock(&mem_lock);
	if (in_alias((u64)addr, len)) {
		Result rc = svcUnmapPhysicalMemory(addr, len);

		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", addr, rc);
			ret = -1;
		}
	} else {
		ret = image_unmap(page_of(addr), len / GX_PAGE);
	}
	mutexUnlock(&mem_lock);
	return ret;
}

/*
 * Shared memory is the kernel's, the one kind of memory it maps at several
 * addresses of a process. It does not come out of the heap but out of what
 * the process has not claimed, and the Homebrew Menu claims everything for
 * the heap: __libnx_initheap() below gives some back.
 */
Handle nx_shared_handles[MAX_SHARED_HANDLES];

/* The kernel has 80 shared memory objects for the whole console, and the
 * system uses some: one program can make fifty small ones. */
size_t host_shared_chunk(void) { return 16UL << 20; }

int host_shared_new(size_t len)
{
	int slot = -1;

	if (!shared_budget)
		return -1;
	mutexLock(&mem_lock);
	for (int i = 0; i < MAX_SHARED_HANDLES && slot < 0; i++)
		if (!nx_shared_handles[i])
			slot = i;
	if (slot >= 0) {
		Result rc = svcCreateSharedMemory(&nx_shared_handles[slot], len, Perm_Rw, Perm_Rw);

		if (R_FAILED(rc)) {
			host_log("gx: no shared memory of %lu KB (%#x)\n", (unsigned long)(len >> 10), rc);
			nx_shared_handles[slot] = 0;
			slot = -1;
		}
	}
	mutexUnlock(&mem_lock);
	return slot;
}

int host_shared_map(int handle, void *addr, size_t len, int prot)
{
	Result rc;

	/* Always as it was created: the kernel refuses its owner any other
	 * permission, so a read-only view is only read-only by convention.
	 * Under the lock like every change to the address space: the console
	 * has been seen to fail to draw (twice, in runs that mapped shared
	 * memory) and it only draws with this lock held. */
	mutexLock(&mem_lock);
	rc = svcMapSharedMemory(nx_shared_handles[handle], addr, len, Perm_Rw);
	mutexUnlock(&mem_lock);

	if (R_FAILED(rc))
		host_log("gx: cannot map shared memory at %p (%#x)\n", addr, rc);
	return R_FAILED(rc) ? -1 : 0;
}

void host_shared_unmap(int handle, void *addr, size_t len)
{
	mutexLock(&mem_lock);
	svcUnmapSharedMemory(nx_shared_handles[handle], addr, len);
	mutexUnlock(&mem_lock);
}

void host_shared_free(int handle)
{
	svcCloseHandle(nx_shared_handles[handle]);
	nx_shared_handles[handle] = 0;
}

/* Replaces libnx's: the heap the Homebrew Menu hands over is all the memory
 * there is, and its top goes back to the system for shared memory. Leaving
 * through the Homebrew Menu is no longer possible after that (it believes the
 * heap is whole), which is why gx ends the process; on the Switch 2 it makes
 * the heap whole again first (nx_hand_back()). */
#define SHARED_BUDGET (384UL << 20)
u64 nx_heap_whole;            /* what svcSetHeapSize() had been given; 0: not changed */
u64 nx_threads_free_before;   /* how many more the process could have had */
/* None on the Switch 2: the game's process homebrew runs in may not create
 * shared memory (no svcCreateSharedMemory in its policy, nor in RO's or
 * HEN's), so shared files get one copy each (gmem.c, alloc_shared()
 * failing). The heap is HOST_HEAP: the rest is the guest's. (A video of 4K
 * that FFmpeg decodes takes up to 800 MB, 25 for each picture.) */
#define HEAP_WORTH_SHARING (~0UL)
#define HOST_HEAP (LOW_SIZE + (3072UL << 20))

void __libnx_initheap(void)
{
	extern char *fake_heap_start, *fake_heap_end;
	u64 region = 0, total;
	void *addr = NULL;
	size_t size;

	if (envHasHeapOverride()) {
		addr = envGetHeapOverrideAddr();
		size = envGetHeapOverrideSize();
		svcGetInfo(&region, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
		total = (u64)addr + size - region;
		/* The host keeps HOST_HEAP (its own memory, the GPU's, the pool
		 * of the images: host_reserve()); the rest goes back, for the
		 * guest's data, which svcMapPhysicalMemory takes from what the
		 * process has not claimed. */
		if (size > HOST_HEAP && region && region <= (u64)addr && !(total & 0x1fffff)) {
			u64 out = (size - HOST_HEAP) & ~0x1fffffUL;
			void *base;

			if (R_SUCCEEDED(svcSetHeapSize(&base, total - out))) {
				size -= out;
				nx_heap_whole = total;
			}
		}
		svcGetInfo(&nx_threads_free_before, InfoType_FreeThreadCount, CUR_PROCESS_HANDLE, 0);
	} else {
		u64 available = 0, used = 0;

		svcGetInfo(&available, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		size = available > used + 0x200000 ? (available - used - 0x200000) & ~0x1fffffUL : 0;
		if (size >= HEAP_WORTH_SHARING) {
			size -= SHARED_BUDGET;
			shared_budget = SHARED_BUDGET;
		}
		if (!size)
			size = 0x2000000 * 16;
		if (R_FAILED(svcSetHeapSize(&addr, size)))
			diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
	}
	fake_heap_start = addr;
	fake_heap_end = (char *)addr + size;
}

void host_flush_icache(void *addr, size_t len)
{
	/* The kernel flushes the instruction cache when it makes pages
	 * executable, which is the only way code appears here. */
}

/* The guest's memory, and the heap as it was. */
Result nx_memory_give_back(void)
{
	const u64 pid_placeholder = 0;
	MemoryInfo info;
	u32 page_info;
	u64 released;
	void *heap;
	Result rc = 0;

	if (leaves && image_unmap(page_of((void *)image_lo), (image_hi - image_lo) / GX_PAGE))
		return MAKERESULT(Module_Libnx, LibnxError_BadInput);
	for (u64 addr = alias_lo; addr < alias_hi; addr = info.addr + info.size) {
		if (R_FAILED(rc = svcQueryMemory(&info, &page_info, addr)) ||
		    (info.type == MemType_Heap && R_FAILED(rc = svcUnmapPhysicalMemory((void *)info.addr, info.size))))
			return rc;
	}
	/* host_low_reserve()'s. */
	if (serviceIsActive(&ro) &&
	    R_FAILED(rc = serviceDispatchInOut(&ro, RO_RELEASE_JIT_CODE, pid_placeholder, released, .in_send_pid = true)))
		return rc;
	return svcSetHeapSize(&heap, nx_heap_whole);
}

/* The first piece of the heap that something still holds on to: a service that
 * has not let go yet, or a stack. 0 if there is none. */
u64 nx_heap_in_use(MemoryInfo *info)
{
	u64 addr = (u64)envGetHeapOverrideAddr(), end = addr + envGetHeapOverrideSize();
	u32 page_info;

	for (; addr < end; addr = info->addr + info->size)
		if (R_FAILED(svcQueryMemory(info, &page_info, addr)) || info->type != MemType_Heap ||
		    info->perm != Perm_Rw || info->attr || info->ipc_refcount || info->device_refcount)
			return addr;
	return 0;
}
