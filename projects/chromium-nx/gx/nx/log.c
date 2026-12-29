/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * log.c - what gx and the guest print: into log.txt, onto the console while it
 * has the screen, and to whoever reads it on the network. And the trials: what
 * may end the program is not tried again when it did.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iosupport.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nx.h"

Mutex nx_print_lock;
FILE *nx_log_file;

/* Where the thread that has nx_print_lock is, for the watchdog to tell when it
 * never lets go: 1 the console, 2 the log. */
volatile int nx_print_stage;

/*
 * The log as it is written, for whoever reads it on the network (port
 * LOG_PORT, log_server()): the last LOG_RING bytes, then what comes, as it
 * comes. The card has it only a quarter of a second later, and only once
 * the program is left; this is the way to watch the app running, and to
 * see its last lines when it dies without a word (the Switch 2's way).
 */
#define LOG_PORT 6100
#define LOG_RING (512 << 10)
static char log_ring[LOG_RING];
static volatile u64 log_ring_end;   /* bytes ever written; under nx_print_lock */

static void log_ring_add(const void *buf, size_t len)
{
	const char *p = buf;

	for (size_t i = 0; i < len; i++)
		log_ring[(log_ring_end + i) % LOG_RING] = p[i];
	__atomic_store_n(&log_ring_end, log_ring_end + len, __ATOMIC_RELEASE);
}

/* Without a thread of its own (nx_log_tick(), from host_input()): the process
 * may have so many, and the Switch's limit (0x10801) had a program
 * refused one, and end. */
static int log_listener = -1, log_client = -1;
static u64 log_sent;

void nx_log_server_start(void)
{
	int listener = socket(AF_INET, SOCK_STREAM, 0), one = 1;
	struct sockaddr_in at = { .sin_family = AF_INET, .sin_port = htons(LOG_PORT) };

	setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	if (listener < 0 || bind(listener, (struct sockaddr *)&at, sizeof(at)) || listen(listener, 2) ||
	    fcntl(listener, F_SETFL, fcntl(listener, F_GETFL, 0) | O_NONBLOCK) < 0) {
		host_log("gx: no log on the network (%d)\n", errno);
		if (listener >= 0)
			close(listener);
		return;
	}
	log_listener = listener;
	host_log("gx: the log is on the network too, port %d\n", LOG_PORT);
}

/* What the reader has not had yet, as much as goes without waiting. */
void nx_log_tick(void)
{
	if (log_listener < 0)
		return;
	if (log_client < 0) {
		int client = accept(log_listener, NULL, NULL);
		u64 end;

		if (client < 0)
			return;
		fcntl(client, F_SETFL, fcntl(client, F_GETFL, 0) | O_NONBLOCK);
		log_client = client;
		end = __atomic_load_n(&log_ring_end, __ATOMIC_ACQUIRE);
		log_sent = end > LOG_RING ? end - LOG_RING : 0;
	}
	for (int i = 0; i < 16; i++) {
		u64 end = __atomic_load_n(&log_ring_end, __ATOMIC_ACQUIRE);
		char chunk[4096];
		size_t n = 0;
		ssize_t r;

		if (end - log_sent > LOG_RING)
			log_sent = end - LOG_RING;   /* fell behind: what is still there */
		while (log_sent + n < end && n < sizeof(chunk)) {
			chunk[n] = log_ring[(log_sent + n) % LOG_RING];
			n++;
		}
		if (!n)
			return;
		r = send(log_client, chunk, n, 0);
		if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return;
		if (r <= 0) {
			close(log_client);
			log_client = -1;
			return;
		}
		log_sent += (u64)r;
	}
}

/*
 * What the card has yet to be given. Only log_writer() waits for the card: a
 * line in every twentieth of a second did it before, 25 ms of whichever thread
 * said it (over a second of a start that loads 190 libraries).
 */
static char log_waiting[256 << 10];
static size_t log_waiting_len;   /* under nx_print_lock */
Mutex nx_log_file_lock;      /* taken before nx_print_lock */

/* Under nx_print_lock. 0: no room. */
static int log_queue(const void *buf, size_t len)
{
	if (len > sizeof(log_waiting) - log_waiting_len)
		return 0;
	memcpy(log_waiting + log_waiting_len, buf, len);
	log_waiting_len += len;
	return 1;
}

/* What fflush() writes is the file system's, in its own process: a program
 * that dies loses only what was not written yet. fsync() ("commit") is for the
 * console switched off. Returns how much there was. */
static size_t write_log(int commit)
{
	static char out[sizeof(log_waiting)];
	size_t len;

	mutexLock(&nx_log_file_lock);
	mutexLock(&nx_print_lock);
	len = log_waiting_len;
	memcpy(out, log_waiting, len);
	log_waiting_len = 0;
	mutexUnlock(&nx_print_lock);
	if (nx_log_file && (len || commit)) {
		fwrite(out, 1, len, nx_log_file);
		fflush(nx_log_file);
		if (commit)
			fsync(fileno(nx_log_file));
	}
	mutexUnlock(&nx_log_file_lock);
	return len;
}

/* Often: a program that is ended by a fault loses what was not written yet, and
 * its last lines are what tells where. The network has every line at once
 * (log_ring). */
static void log_writer(void *arg)
{
	u64 started = armGetSystemTick(), committed = started;
	int uncommitted = 0;

	for (;;) {
		u64 now = armGetSystemTick();
		int commit = uncommitted && armTicksToNs(now - committed) > 2000000000ULL;

		if (write_log(commit))
			uncommitted = 1;
		if (commit) {
			uncommitted = 0;
			committed = now;
		}
		svcSleepThread(gx_trace ? 20000000ULL :
			       armTicksToNs(now - started) < 20000000000ULL ? 50000000ULL : 20000000ULL);
	}
}

void host_console_write(int fd, const void *buf, size_t len)
{
	/* In pieces that log_queue() has room for. */
	for (; len > sizeof(log_waiting); len -= sizeof(log_waiting)) {
		host_console_write(fd, buf, sizeof(log_waiting));
		buf = (const char *)buf + sizeof(log_waiting);
	}
	mutexLock(&nx_print_lock);
	log_ring_add(buf, len);
	nx_print_stage = 1;
	/* The console only under nx_screen_lock: libnx takes a buffer of the
	 * screen when text is drawn as well as in consoleUpdate(), and two
	 * threads doing so at once stopped both for good, this one with the
	 * log in hand and every thread of the kernel waiting on it. Not for
	 * long either: the text is in the log anyway. */
	/* Not the traced syscalls ("[<thread>] sys"): the screen is slow. */
	if (nx_console_on == SCREEN_LOG && !(gx_trace && len > 1 && ((const char *)buf)[0] == '[' && ((const char *)buf)[1] != ' ')) {
		int locked = 0;

		for (int i = 0; i < 20 && !(locked = mutexTryLock(&nx_screen_lock)); i++)
			svcSleepThread(1000000ULL);
		if (locked) {
			if (nx_console_on == SCREEN_LOG)
				fwrite(buf, 1, len, stdout);
			mutexUnlock(&nx_screen_lock);
		}
	}
	nx_print_stage = 2;
	/* Full: the card first, by whoever has more to say. */
	while (nx_log_file && !log_queue(buf, len)) {
		mutexUnlock(&nx_print_lock);
		write_log(0);
		mutexLock(&nx_print_lock);
	}
	nx_print_stage = 0;
	mutexUnlock(&nx_print_lock);
}

static ssize_t stderr_to_log(struct _reent *r, void *fd, const char *ptr, size_t len)
{
	host_console_write(2, ptr, len);
	return len;
}

void nx_log_open(void)
{
	/* What the graphics driver (OunceVK, Mesa) says goes to stderr: into the log. */
	static const devoptab_t dotab_log = { .name = "log", .write_r = stderr_to_log };

	/* How it ended last time is often known only from there. */
	remove(GX_DIR "/log-before.txt");
	rename(GX_DIR "/log.txt", GX_DIR "/log-before.txt");
	nx_log_file = fopen(GX_DIR "/log.txt", "w");
	if (nx_log_file) {
		setvbuf(nx_log_file, NULL, _IOFBF, 64 << 10);
		if (R_FAILED(nx_thread_helper("log", log_writer, 0x8000, 0x2C)))
			host_log("gx: no thread for the log: it is written once it is full or synced\n");
	}
	devoptab_list[STD_ERR] = &dotab_log;
	/* NVK's own errors, with the stage the GPU failed to open at. */
	setenv("NVK_DEBUG", "errors", 1);
}

void nx_sync_log(void)
{
	write_log(1);
}

/* The file of a trial holds the build that began it. */
static const char this_build[] = __DATE__ " " __TIME__;

static void trial_path(char path[static 128], const char *name)
{
	snprintf(path, 128, GX_DIR "/%s.trial", name);
}

int nx_trial_failed(const char *name)
{
	char path[128], build[sizeof(this_build)] = "";
	FILE *file;

	trial_path(path, name);
	file = fopen(path, "r");
	if (!file)
		return 0;
	fread(build, 1, sizeof(build) - 1, file);
	fclose(file);
	if (strcmp(build, this_build))
		return 0;
	host_log("gx: the program ended during %s last time (%s)\n", name, path);
	return 1;
}

int host_trial_begin(const char *name)
{
	char path[128];
	FILE *file;

	/* Closing the app at that moment looks the same as a crash, so this
	 * start does without, and the next one tries again. */
	if (nx_trial_failed(name)) {
		host_trial_end(name);
		return 0;
	}
	trial_path(path, name);
	file = fopen(path, "w");
	if (!file || fwrite(this_build, 1, sizeof(this_build) - 1, file) != sizeof(this_build) - 1 ||
	    fflush(file) || fsync(fileno(file)))
		host_log("gx: %s cannot be written: if %s ends the program, it will again\n", path, name);
	if (file)
		fclose(file);
	return 1;
}

void host_trial_end(const char *name)
{
	char path[128];

	trial_path(path, name);
	if (remove(path))
		host_log("gx: %s cannot be deleted\n", path);
}

void host_log(const char *fmt, ...)
{
	char buf[512];
	va_list ap;
	int n;

	static u64 started;
	int at = 0;

	/* The lines of our own say when, in seconds from the start. */
	if (!started)
		started = armGetSystemTick();
	if (fmt[0] == 'g' && fmt[1] == 'x' && fmt[2] == ':') {
		u64 ms = armTicksToNs(armGetSystemTick() - started) / 1000000;

		at = snprintf(buf, sizeof(buf), "[%4lu.%03lu] ", (unsigned long)(ms / 1000),
			      (unsigned long)(ms % 1000));
	}
	va_start(ap, fmt);
	n = at + vsnprintf(buf + at, sizeof(buf) - at, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(buf) - 1)
		n = sizeof(buf) - 1;
	host_console_write(2, buf, n);
}

void nx_kernel_print(const char *str, int len)
{
	host_console_write(2, str, len);
}
