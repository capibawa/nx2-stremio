/* disk - threads that go on writing to pages of files the kernel is just
 * writing to the disk (/root, -p): the console's kernel makes memory read-only
 * while another process reads it, and host_posix.c does so too. */
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FILES 4
#define SIZE (256 << 10)
#define PIECE 100
#define SECONDS 5

static int fds[FILES];
static atomic_int done, failed;

static unsigned char byte_of(int file, int round, int at)
{
	return file * 61 + round * 7 + at / PIECE;
}

static int last_round[FILES];

static void *writer(void *arg)
{
	int file = (int)(long)arg, round = 0;

	for (; !done; round++)
		for (int at = 0; at < SIZE; at += PIECE) {
			unsigned char piece[PIECE];

			memset(piece, byte_of(file, round, at), sizeof(piece));
			if (pwrite(fds[file], piece, sizeof(piece), at) != sizeof(piece))
				failed = 1;
		}
	last_round[file] = round - 1;
	return NULL;
}

int main(void)
{
	pthread_t threads[FILES];
	time_t start = time(NULL);
	int syncs = 0;

	for (long i = 0; i < FILES; i++) {
		char name[32];

		snprintf(name, sizeof(name), "/root/disk-test-%ld", i);
		fds[i] = open(name, O_RDWR | O_CREAT | O_TRUNC, 0600);
		if (fds[i] < 0) {
			perror(name);
			printf("FAIL\n");
			return 1;
		}
		unlink(name);
		pthread_create(&threads[i], NULL, writer, (void *)i);
	}
	for (; time(NULL) - start < SECONDS; syncs++)
		if (fsync(fds[syncs % FILES]))
			failed = 1;
	done = 1;
	for (int i = 0; i < FILES; i++)
		pthread_join(threads[i], NULL);

	/* What the disk has, not the kernel's memory. */
	for (int i = 0; i < FILES; i++) {
		fsync(fds[i]);
		posix_fadvise(fds[i], 0, 0, POSIX_FADV_DONTNEED);
		for (int at = 0; at < SIZE; at += PIECE) {
			unsigned char piece[PIECE], want = byte_of(i, last_round[i], at);

			if (pread(fds[i], piece, sizeof(piece), at) != sizeof(piece))
				failed = 1;
			for (int k = 0; k < PIECE; k++)
				failed |= piece[k] != want;
		}
	}
	printf("%d times to the disk\n%s\n", syncs, failed ? "FAIL" : "PASS");
	return failed;
}
