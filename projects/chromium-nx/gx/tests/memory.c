/* memory - what the console does with memory when it is short of it: data that a
 * program let go of is given back, and is zeroes when it is used again. And the
 * gap between the console's two places for memory, which belongs to others:
 * nothing can be mapped there. */
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#define SIZE (64UL << 20)

static int fail(const char *what)
{
	printf("FAIL: %s\n", what);
	return 1;
}

int main(void)
{
	/* programs are in the first 512 MB, data from 6 GB on (host_posix.c) */
	char *gap = (char *)(((unsigned long)main & ~0xffffUL) + (2UL << 30));
	char *data = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (data == MAP_FAILED)
		return fail("no memory");
	for (int round = 0; round < 3; round++) {
		for (size_t i = 0; i < SIZE; i += 512)
			if (data[i])
				return fail("memory used again is not zeroes");
		memset(data, 0x5a, SIZE);
		if (round < 1 && (mprotect(data, SIZE, PROT_NONE) || madvise(data, SIZE, MADV_DONTNEED) ||
				  mprotect(data, SIZE, PROT_READ | PROT_WRITE)))
			return fail("memory cannot be let go of");
		/* still accessible: cleared and kept */
		if (round == 1 && madvise(data, SIZE, MADV_DONTNEED))
			return fail("memory in use cannot be cleared");
	}
	if (mmap(gap, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED)
		return fail("mapped in the gap");
	if (mmap(gap, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == MAP_FAILED)
		return fail("a wish for the gap is not taken elsewhere");
	puts("PASS");
	return 0;
}
