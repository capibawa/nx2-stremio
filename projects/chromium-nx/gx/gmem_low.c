/*
 * gmem_low.c - guest memory below 4 GB.
 *
 * Android's runtime keeps its objects there: its references are 32 bits. It
 * asks for an address below 4 GB (a hint) after asking msync() whether the
 * pages are free. The arena is elsewhere, so this is one block of its own,
 * readable and writable for as long as the guest runs; protections in it are
 * only noted by the guest, as for the arena's data (gmem.c). No code goes here.
 */
#define _GNU_SOURCE   /* memrchr */
#include <string.h>
#include <lkl.h>
#include "gx.h"

#define LOW_END (1UL << 32)
#define PAGES (LOW_END / GX_PAGE)

static uint8_t used[PAGES];
static uint64_t lo, hi;
static struct host_lock *lock;

int gmem_low_init(void)
{
	size_t len = 0;
	void *addr = host_low_reserve(&len);

	if (!addr)
		return -1;
	lo = (uint64_t)addr;
	hi = lo + len;
	lock = host_lock_new();
	host_log("gx: %lu MB for the guest below 4 GB, at %#lx\n", (unsigned long)(len >> 20), (unsigned long)lo);
	return 0;
}

void gmem_low_forget(void)
{
	memset(&used[lo / GX_PAGE], 0, (hi - lo) / GX_PAGE);
}

int gmem_low_has(uint64_t addr, uint64_t len)
{
	return addr >= lo && addr < hi && len <= hi - addr;
}

static int any_used(uint64_t addr, uint64_t size)
{
	return memchr(&used[addr / GX_PAGE], 1, size / GX_PAGE) != NULL;
}

static int all_used(uint64_t addr, uint64_t size)
{
	return memchr(&used[addr / GX_PAGE], 0, size / GX_PAGE) == NULL;
}

/* The first free run of size, at or after the address asked for if there is
 * one; 0 if none. */
static uint64_t find_free(uint64_t size, uint64_t from)
{
	for (int pass = 0; pass < 2; pass++, from = lo) {
		uint64_t at = from < lo ? lo : from;

		while (gmem_low_has(at, size)) {
			uint8_t *hit = memrchr(&used[at / GX_PAGE], 1, size / GX_PAGE);

			if (!hit)
				return at;
			at = (uint64_t)(hit - used + 1) * GX_PAGE;
		}
	}
	return 0;
}

/* In the arena. */
static int all_mapped(uint64_t addr, uint64_t size)
{
	for (uint64_t at = addr; at < addr + size; at += GX_PAGE) {
		int state = gmem_page_state(at);

		if (state < 0 || !(state & 0x80 /* PG_USED */))
			return 0;
	}
	return 1;
}

/* Returns 0 if this mapping is not for here. A hint below 4 GB is: the runtime
 * takes any address below 4 GB for it, and would try each page's in turn. */
long gmem_low_mmap(uint64_t addr, uint64_t len, int prot, int flags, int fd, uint64_t off)
{
	uint64_t size = GX_PAGE_UP(len);
	int fixed = flags & (GX_MAP_FIXED | GX_MAP_FIXED_NOREPLACE);
	long ret;

	if (!len || !addr || addr >= LOW_END)
		return 0;
	if ((addr & (GX_PAGE - 1)) || (prot & GX_PROT_EXEC) ||
	    (!(flags & GX_MAP_ANONYMOUS) && (flags & GX_MAP_SHARED)) ||
	    (fixed && !gmem_low_has(addr, size)))
		return -GX_ENOMEM;
	host_lock_acquire(lock);
	if ((flags & GX_MAP_FIXED_NOREPLACE) && any_used(addr, size)) {
		host_lock_release(lock);
		return -17; /* EEXIST */
	}
	if (!fixed && !(addr = find_free(size, addr))) {
		host_lock_release(lock);
		return -GX_ENOMEM;
	}
	ret = (long)addr;
	memset(&used[addr / GX_PAGE], 1, size / GX_PAGE);
	host_lock_release(lock);
	memset((void *)addr, 0, size);
	for (uint64_t done = 0; !(flags & GX_MAP_ANONYMOUS) && done < len;) {
		long n = lkl_sys_pread64(fd, (char *)addr + done, len - done, off + done);

		if (n < 0) {
			gmem_low_munmap(addr, len);
			ret = n;
		}
		if (n <= 0)
			break;
		done += n;
	}
	return ret;
}

long gmem_low_munmap(uint64_t addr, uint64_t len)
{
	host_lock_acquire(lock);
	memset(&used[addr / GX_PAGE], 0, GX_PAGE_UP(len) / GX_PAGE);
	host_lock_release(lock);
	return 0;
}

long gmem_low_mprotect(uint64_t addr, uint64_t len, int prot)
{
	if (!all_used(addr, GX_PAGE_UP(len)))
		return -GX_ENOMEM;
	return prot & GX_PROT_EXEC ? -13 /* EACCES */ : 0;
}

long gmem_low_madvise(uint64_t addr, uint64_t len, int advice)
{
	if (advice == 4 /* MADV_DONTNEED */)
		memset((void *)addr, 0, GX_PAGE_UP(len));
	return 0;
}

/* Whether all of it is mapped. Addresses below 4 GB that are not ours are said
 * to be, so that the guest looks for room further on. */
long gmem_low_msync(uint64_t addr, uint64_t len)
{
	uint64_t size = GX_PAGE_UP(len);

	if (gmem_low_has(addr, size))
		return all_used(addr, size) ? 0 : -GX_ENOMEM;
	if (addr < LOW_END)
		return 0;
	return all_mapped(addr, size) ? 0 : -GX_ENOMEM;
}

/* Bionic's locks on musl (bionic_translation) ask this of a pointer to know
 * whether it is one: nothing below 4 GB is mapped but what is ours. */
long gmem_mincore(uint64_t addr, uint64_t len, uint8_t *vec)
{
	uint64_t size = GX_PAGE_UP(len);

	if (addr & (GX_PAGE - 1))
		return -GX_EINVAL;
	if (gmem_low_has(addr, size) ? !all_used(addr, size) : !all_mapped(addr, size))
		return -GX_ENOMEM;
	memset(vec, 1, size / GX_PAGE);
	return 0;
}
