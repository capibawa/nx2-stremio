/*
 * What differs between Android's C library and musl. Each function here takes the place of Android's of the same name without bionic_
 * (linker/linker.c): those that musl lacks, and those that it has with other numbers or structures. The rest is musl's own.
 * The build tells (build/image/libraries.py) if an app's library wants a function that neither has.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <mntent.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>

/* ---- the system ---- */

int *bionic___errno(void) { return &errno; }

/* musl's text is put into the buffer, too, but the result is a number. */
char *bionic___gnu_strerror_r(int number, char *buffer, size_t size)
{
	int saved = errno;

	strerror_r(number, buffer, size);
	errno = saved;
	return buffer;
}

long bionic_sysconf(int name)
{
	static const short names[] = {
	[0x0] = _SC_ARG_MAX, [0x1] = _SC_BC_BASE_MAX, [0x2] = _SC_BC_DIM_MAX, [0x3] = _SC_BC_SCALE_MAX, [0x4] = _SC_BC_STRING_MAX, [0x5] = _SC_CHILD_MAX,
	[0x6] = _SC_CLK_TCK, [0x7] = _SC_COLL_WEIGHTS_MAX, [0x8] = _SC_EXPR_NEST_MAX, [0x9] = _SC_LINE_MAX, [0xa] = _SC_NGROUPS_MAX, [0xb] = _SC_OPEN_MAX,
	[0xc] = _SC_PASS_MAX, [0xd] = _SC_2_C_BIND, [0xe] = _SC_2_C_DEV, [0x10] = _SC_2_CHAR_TERM, [0x11] = _SC_2_FORT_DEV, [0x12] = _SC_2_FORT_RUN,
	[0x13] = _SC_2_LOCALEDEF, [0x14] = _SC_2_SW_DEV, [0x15] = _SC_2_UPE, [0x16] = _SC_2_VERSION, [0x17] = _SC_JOB_CONTROL, [0x18] = _SC_SAVED_IDS,
	[0x19] = _SC_VERSION, [0x1a] = _SC_RE_DUP_MAX, [0x1b] = _SC_STREAM_MAX, [0x1c] = _SC_TZNAME_MAX, [0x1d] = _SC_XOPEN_CRYPT,
	[0x1e] = _SC_XOPEN_ENH_I18N, [0x1f] = _SC_XOPEN_SHM, [0x20] = _SC_XOPEN_VERSION, [0x21] = _SC_XOPEN_XCU_VERSION, [0x22] = _SC_XOPEN_REALTIME,
	[0x23] = _SC_XOPEN_REALTIME_THREADS, [0x24] = _SC_XOPEN_LEGACY, [0x25] = _SC_ATEXIT_MAX, [0x26] = _SC_IOV_MAX, [0x27] = _SC_PAGESIZE,
	[0x28] = _SC_PAGE_SIZE, [0x29] = _SC_XOPEN_UNIX, [0x2a] = _SC_XBS5_ILP32_OFF32, [0x2b] = _SC_XBS5_ILP32_OFFBIG, [0x2c] = _SC_XBS5_LP64_OFF64,
	[0x2d] = _SC_XBS5_LPBIG_OFFBIG, [0x2e] = _SC_AIO_LISTIO_MAX, [0x2f] = _SC_AIO_MAX, [0x30] = _SC_AIO_PRIO_DELTA_MAX, [0x31] = _SC_DELAYTIMER_MAX,
	[0x32] = _SC_MQ_OPEN_MAX, [0x33] = _SC_MQ_PRIO_MAX, [0x34] = _SC_RTSIG_MAX, [0x35] = _SC_SEM_NSEMS_MAX, [0x36] = _SC_SEM_VALUE_MAX,
	[0x37] = _SC_SIGQUEUE_MAX, [0x38] = _SC_TIMER_MAX, [0x39] = _SC_ASYNCHRONOUS_IO, [0x3a] = _SC_FSYNC, [0x3b] = _SC_MAPPED_FILES,
	[0x3c] = _SC_MEMLOCK, [0x3d] = _SC_MEMLOCK_RANGE, [0x3e] = _SC_MEMORY_PROTECTION, [0x3f] = _SC_MESSAGE_PASSING, [0x40] = _SC_PRIORITIZED_IO,
	[0x41] = _SC_PRIORITY_SCHEDULING, [0x42] = _SC_REALTIME_SIGNALS, [0x43] = _SC_SEMAPHORES, [0x44] = _SC_SHARED_MEMORY_OBJECTS,
	[0x45] = _SC_SYNCHRONIZED_IO, [0x46] = _SC_TIMERS, [0x47] = _SC_GETGR_R_SIZE_MAX, [0x48] = _SC_GETPW_R_SIZE_MAX, [0x49] = _SC_LOGIN_NAME_MAX,
	[0x4a] = _SC_THREAD_DESTRUCTOR_ITERATIONS, [0x4b] = _SC_THREAD_KEYS_MAX, [0x4c] = _SC_THREAD_STACK_MIN, [0x4d] = _SC_THREAD_THREADS_MAX,
	[0x4e] = _SC_TTY_NAME_MAX, [0x4f] = _SC_THREADS, [0x50] = _SC_THREAD_ATTR_STACKADDR, [0x51] = _SC_THREAD_ATTR_STACKSIZE,
	[0x52] = _SC_THREAD_PRIORITY_SCHEDULING, [0x53] = _SC_THREAD_PRIO_INHERIT, [0x54] = _SC_THREAD_PRIO_PROTECT, [0x55] = _SC_THREAD_SAFE_FUNCTIONS,
	[0x60] = _SC_NPROCESSORS_CONF, [0x61] = _SC_NPROCESSORS_ONLN, [0x62] = _SC_PHYS_PAGES, [0x63] = _SC_AVPHYS_PAGES, [0x64] = _SC_MONOTONIC_CLOCK,
	[0x65] = _SC_2_PBS, [0x66] = _SC_2_PBS_ACCOUNTING, [0x67] = _SC_2_PBS_CHECKPOINT, [0x68] = _SC_2_PBS_LOCATE, [0x69] = _SC_2_PBS_MESSAGE,
	[0x6a] = _SC_2_PBS_TRACK, [0x6b] = _SC_ADVISORY_INFO, [0x6c] = _SC_BARRIERS, [0x6d] = _SC_CLOCK_SELECTION, [0x6e] = _SC_CPUTIME,
	[0x6f] = _SC_HOST_NAME_MAX, [0x70] = _SC_IPV6, [0x71] = _SC_RAW_SOCKETS, [0x72] = _SC_READER_WRITER_LOCKS, [0x73] = _SC_REGEXP, [0x74] = _SC_SHELL,
	[0x75] = _SC_SPAWN, [0x76] = _SC_SPIN_LOCKS, [0x77] = _SC_SPORADIC_SERVER, [0x78] = _SC_SS_REPL_MAX, [0x79] = _SC_SYMLOOP_MAX,
	[0x7a] = _SC_THREAD_CPUTIME, [0x7b] = _SC_THREAD_PROCESS_SHARED, [0x7c] = _SC_THREAD_ROBUST_PRIO_INHERIT, [0x7d] = _SC_THREAD_ROBUST_PRIO_PROTECT,
	[0x7e] = _SC_THREAD_SPORADIC_SERVER, [0x7f] = _SC_TIMEOUTS, [0x80] = _SC_TRACE, [0x81] = _SC_TRACE_EVENT_FILTER, [0x82] = _SC_TRACE_EVENT_NAME_MAX,
	[0x83] = _SC_TRACE_INHERIT, [0x84] = _SC_TRACE_LOG, [0x85] = _SC_TRACE_NAME_MAX, [0x86] = _SC_TRACE_SYS_MAX, [0x87] = _SC_TRACE_USER_EVENT_MAX,
	[0x88] = _SC_TYPED_MEMORY_OBJECTS, [0x89] = _SC_V7_ILP32_OFF32, [0x8a] = _SC_V7_ILP32_OFFBIG, [0x8b] = _SC_V7_LP64_OFF64,
	[0x8c] = _SC_V7_LPBIG_OFFBIG, [0x8d] = _SC_XOPEN_STREAMS,
	};

	if (name < 0 || name >= (int)(sizeof(names) / sizeof(*names)) || (!names[name] && name)) {
		fprintf(stderr, "bionic_translation: sysconf(%#x) is not known\n", name);
		errno = EINVAL;
		return -1;
	}
	return sysconf(names[name]);
}

/* No property is known but this: the size of a value is 92 at most. */
int bionic___system_property_get(const char *name, char *value)
{
	strcpy(value, strcmp(name, "ro.build.version.sdk") ? "" : "21");
	return strlen(value);
}

/* Android has these languages only. */
char *bionic_setlocale(int category, const char *locale)
{
	if (!locale)
		return setlocale(category, NULL);
	if (!strcmp(locale, "") || !strcmp(locale, "C.UTF-8") || !strcmp(locale, "en_US.UTF-8"))
		return setlocale(category, "C.UTF-8");
	if (!strcmp(locale, "C") || !strcmp(locale, "POSIX"))
		return setlocale(category, "C");
	errno = ENOENT;
	return NULL;
}
long long bionic_strtoll_l(const char *text, char **end, int base, locale_t locale) { return strtoll(text, end, base); }
unsigned long long bionic_strtoull_l(const char *text, char **end, int base, locale_t locale) { return strtoull(text, end, base); }

const char *bionic_getprogname(void) { return "stremio"; }

void bionic_arc4random_buf(void *buffer, size_t size)
{
	/* 256 bytes at most at a time */
	for (size_t part; size; buffer = (char *)buffer + part, size -= part) {
		part = size < 256 ? size : 256;
		if (getentropy(buffer, part))
			abort();
	}
}

int bionic___register_atfork(void (*before)(void), void (*parent)(void), void (*child)(void), void *library) { return pthread_atfork(before, parent, child); }
struct cmsghdr *bionic___cmsg_nxthdr(struct msghdr *message, struct cmsghdr *c) { return CMSG_NXTHDR(message, c); }

/* ---- the end of a thread, and of the program ---- */

struct at_end {
	void (*call)(void *);
	void *object;
	struct at_end *next;
};
static pthread_key_t ends;

static void run_ends(void *first)
{
	for (struct at_end *e = first, *next; e; e = next) {
		next = e->next;
		e->call(e->object);
		free(e);
	}
}

static void make_ends(void) { pthread_key_create(&ends, run_ends); }

int bionic___cxa_thread_atexit_impl(void (*call)(void *), void *object, void *library)
{
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	struct at_end *e = malloc(sizeof(*e));

	if (!e)
		return -1;
	pthread_once(&once, make_ends);
	*e = (struct at_end){ call, object, pthread_getspecific(ends) };
	return pthread_setspecific(ends, e);
}

void bionic_android_set_abort_message(const char *text) { fprintf(stderr, "abort: %s\n", text); }
void bionic___stack_chk_fail(void) { abort(); }

void bionic___assert2(const char *file, int line, const char *function, const char *what)
{
	fprintf(stderr, "%s:%d: %s: assertion \"%s\" failed\n", file, line, function, what);
	abort();
}
void bionic___assert(const char *file, int line, const char *what) { bionic___assert2(file, line, "", what); }

/* ---- signals: Android's set of them is one number ---- */

struct bionic_sigaction {
	int flags;
	void (*handler)(int);
	unsigned long mask;
	void (*restorer)(void);
};
#define RESERVED (7UL << 31)   /* 32 to 34, by musl */

int bionic_sigaddset(unsigned long *set, int signal)
{
	if (signal < 1 || signal > 64) {
		errno = EINVAL;
		return -1;
	}
	*set |= 1UL << (signal - 1);
	return 0;
}

int bionic_sigismember(const unsigned long *set, int signal)
{
	if (signal < 1 || signal > 64) {
		errno = EINVAL;
		return -1;
	}
	return *set >> (signal - 1) & 1;
}

/* Node and Rust install their own handlers for memory faults. The Android
 * runtime needs its own: it turns such faults into NullPointerException. */
static bool of_the_runtime(int signal) { return signal == SIGSEGV || signal == SIGBUS || signal == SIGILL || signal == SIGFPE || signal == SIGTRAP; }

int bionic_sigaction(int signal, const struct bionic_sigaction *new, struct bionic_sigaction *old)
{
	struct sigaction ours = { 0 }, before = { 0 };
	int result;

	if (new && of_the_runtime(signal)) {
		if (old)
			*old = (struct bionic_sigaction){ 0 };
		return 0;
	}
	if (new) {
		ours.sa_handler = new->handler;
		ours.sa_flags = new->flags;
		*(unsigned long *)&ours.sa_mask = new->mask & ~RESERVED;
	}
	/* 33: Android's own, for the stack of another thread */
	result = sigaction(signal == 33 ? SIGRTMIN : signal, new ? &ours : NULL, old ? &before : NULL);
	if (old)
		*old = (struct bionic_sigaction){ before.sa_flags, before.sa_handler, *(unsigned long *)&before.sa_mask };
	return result;
}

void (*bionic_signal(int number, void (*handler)(int)))(int) { return of_the_runtime(number) ? SIG_DFL : signal(number, handler); }

/* ---- variables of the environment ---- */

static const char *own_home;
__attribute__((constructor)) static void note_home(void) { own_home = getenv("HOME"); }

char *bionic_getenv(const char *name)
{
	char *value = getenv(name);

	/* An app on Android starts without it, but one that it sets has to be seen: VLC does so for the folder of its fonts' list. */
	if (!strcmp(name, "HOME") && value == own_home)
		return NULL;
	if (!strcmp(name, "ANDROID_ROOT"))
		return "/system";
	if (!strcmp(name, "FONTCONFIG_FILE"))
		return "/etc/fonts/players.conf";   /* VLC and MPV bring a fontconfig of their own */
	return value;
}

/* musl's, for the whole program: it frees the list of variables when it grows, and a text when another takes its place, also under a thread
 * that reads them. Stremio's core asks for TMPDIR while the app sets a few. So what was in use stays where it is. */
int setenv(const char *name, const char *value, int overwrite)
{
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
	size_t length = name ? strlen(name) : 0, n = 0;
	char *text = NULL, **list, **longer;
	int result = 0;

	if (!length || strchr(name, '=')) {
		errno = EINVAL;
		return -1;
	}
	pthread_mutex_lock(&lock);
	for (list = environ; list && list[n] && (strncmp(list[n], name, length) || list[n][length] != '='); n++)
		;
	if (list && list[n] && !overwrite) {
		;
	} else if (asprintf(&text, "%s=%s", name, value) < 0) {
		result = -1;
	} else if (list && list[n]) {
		__atomic_store_n(&list[n], text, __ATOMIC_RELEASE);
	} else if ((longer = malloc((n + 2) * sizeof(*longer)))) {
		if (n)
			memcpy(longer, list, n * sizeof(*longer));
		longer[n] = text;
		longer[n + 1] = NULL;
		__atomic_store_n(&environ, longer, __ATOMIC_RELEASE);
	} else {
		free(text);
		result = -1;
	}
	pthread_mutex_unlock(&lock);
	return result;
}

/* ---- names of the network: flags and errors have other numbers. Node ends the program at an error that it does not know ---- */

static int with_flags(int flags, const int (*map)[2], int count)
{
	int ours = 0;

	for (int i = 0; i < count; i++)
		if (flags & map[i][0])
			ours |= map[i][1];
	return ours;
}

static int name_error(int error)
{
	switch (error) {
	case 0: return 0;
	case EAI_ADDRFAMILY: return 1;
	case EAI_AGAIN: return 2;
	case EAI_BADFLAGS: return 3;
	case EAI_FAMILY: return 5;
	case EAI_MEMORY: return 6;
	case EAI_NODATA: return 7;
	case EAI_NONAME: return 8;
	case EAI_SERVICE: return 9;
	case EAI_SOCKTYPE: return 10;
	case EAI_SYSTEM: return 11;
	case EAI_OVERFLOW: return 14;
	default: return 4;   /* EAI_FAIL */
	}
}

const char *bionic_gai_strerror(int error)
{
	static const char *const texts[] = { "Success", "Address family for hostname not supported", "Temporary failure in name resolution", "Invalid value for ai_flags",
		"Non-recoverable failure in name resolution", "ai_family not supported", "Memory allocation failure", "No address associated with hostname",
		"Name or service not known", "Servname not supported for ai_socktype", "ai_socktype not supported", "System error", "Invalid value for hints",
		"Resolved protocol is unknown", "Argument buffer overflow" };

	return error >= 0 && error < (int)(sizeof(texts) / sizeof(*texts)) ? texts[error] : "Unknown error";
}

/* musl's struct addrinfo, but for the order of these two. Its freeaddrinfo() looks at neither. */
struct bionic_addrinfo {
	int flags, family, type, protocol;
	socklen_t length;
	char *name;
	struct sockaddr *address;
	struct bionic_addrinfo *next;
};
_Static_assert(sizeof(struct bionic_addrinfo) == sizeof(struct addrinfo), "as large as musl's");

int bionic_getaddrinfo(const char *host, const char *service, const struct bionic_addrinfo *hints, struct bionic_addrinfo **found)
{
	static const int flags[][2] = { { 1, AI_PASSIVE }, { 2, AI_CANONNAME }, { 4, AI_NUMERICHOST }, { 8, AI_NUMERICSERV }, { 0x100, AI_ALL }, { 0x400, AI_ADDRCONFIG }, { 0x800, AI_V4MAPPED } };
	struct addrinfo ours = { 0 }, *first = NULL;
	int error;

	if (hints) {
		ours.ai_flags = with_flags(hints->flags, flags, 7);
		ours.ai_family = hints->family;
		ours.ai_socktype = hints->type;
		ours.ai_protocol = hints->protocol;
	}
	error = getaddrinfo(host, service, hints ? &ours : NULL, &first);
	for (struct addrinfo *a = first; !error && a; a = a->ai_next) {
		char *name = a->ai_canonname;
		struct sockaddr *address = a->ai_addr;

		((struct bionic_addrinfo *)a)->name = name;
		((struct bionic_addrinfo *)a)->address = address;
	}
	if (!error)
		*found = (struct bionic_addrinfo *)first;
	return name_error(error);
}

int bionic_getnameinfo(const struct sockaddr *address, socklen_t length, char *host, size_t hosts, char *service, size_t services, int flags)
{
	static const int map[][2] = { { 1, NI_NOFQDN }, { 2, NI_NUMERICHOST }, { 4, NI_NAMEREQD }, { 8, NI_NUMERICSERV }, { 0x10, NI_DGRAM } };

	return name_error(getnameinfo(address, length, host, hosts, service, services, with_flags(flags, map, 5)));
}

/* ---- files: the layer has some of Android's elsewhere ---- */

static bool (*override)(char **path);
void libc_bio_set_apply_path_overrides_func(bool (*function)(char **path)) { override = function; }

/* also bionic_open64() */
int bionic_open(char *path, int flags, ...)
{
	bool made;
	va_list list;
	int file;

	va_start(list, flags);
	made = override && override(&path);
	file = open(path, flags, flags & (O_CREAT | O_TMPFILE) ? va_arg(list, int) : 0);
	va_end(list);
	if (made)
		free(path);
	return file;
}
int bionic___open_2(char *path, int flags) { return bionic_open(path, flags); }

FILE *bionic_fopen(char *path, const char *mode)
{
	bool made = override && override(&path);
	FILE *file = fopen(path, mode);

	if (made)
		free(path);
	return file;
}

/* stdin, stdout and stderr are three structures in a row for libraries made for Android before 6.0: each function that takes a FILE has to know them. */
const _Alignas(8) char bionic___sF[3][152];

static FILE *real(FILE *file)
{
	size_t n = ((const char *)file - bionic___sF[0]) / sizeof(*bionic___sF);

	return n == 0 ? stdin : n == 1 ? stdout : n == 2 ? stderr : file;
}

#define ONE(result, name) result bionic_##name(FILE *f) { return name(real(f)); }
#define AFTER(result, name, type) result bionic_##name(type x, FILE *f) { return name(x, real(f)); }
ONE(int, fclose) ONE(int, pclose) ONE(int, fflush) ONE(int, fileno) ONE(int, feof) ONE(int, ferror) ONE(void, clearerr) ONE(void, rewind) ONE(long, ftell) ONE(off_t, ftello)
ONE(void, flockfile) ONE(int, ftrylockfile) ONE(void, funlockfile) ONE(int, endmntent)
ONE(int, fgetc) ONE(int, getc) ONE(int, getc_unlocked) ONE(wint_t, fgetwc) ONE(wint_t, getwc)
AFTER(int, fputc, int) AFTER(int, putc, int) AFTER(int, putc_unlocked, int) AFTER(int, ungetc, int) AFTER(int, fputs, const char *)
AFTER(wint_t, fputwc, wchar_t) AFTER(wint_t, putwc, wchar_t) AFTER(wint_t, ungetwc, wint_t) AFTER(int, fputws, const wchar_t *)
size_t bionic_fread(void *data, size_t size, size_t count, FILE *f) { return fread(data, size, count, real(f)); }
size_t bionic_fwrite(const void *data, size_t size, size_t count, FILE *f) { return fwrite(data, size, count, real(f)); }
char *bionic_fgets(char *text, int size, FILE *f) { return fgets(text, size, real(f)); }
ssize_t bionic_getline(char **text, size_t *size, FILE *f) { return getline(text, size, real(f)); }
ssize_t bionic_getdelim(char **text, size_t *size, int end, FILE *f) { return getdelim(text, size, end, real(f)); }
int bionic_fseek(FILE *f, long offset, int from) { return fseek(real(f), offset, from); }
int bionic_fseeko(FILE *f, off_t offset, int from) { return fseeko(real(f), offset, from); }
void bionic_setbuf(FILE *f, char *buffer) { setbuf(real(f), buffer); }
int bionic_setvbuf(FILE *f, char *buffer, int mode, size_t size) { return setvbuf(real(f), buffer, mode, size); }
FILE *bionic_freopen(const char *path, const char *mode, FILE *f) { return freopen(path, mode, real(f)); }
struct mntent *bionic_getmntent_r(FILE *f, struct mntent *entry, char *buffer, int size) { return getmntent_r(real(f), entry, buffer, size); }
int bionic_vfscanf(FILE *f, const char *format, va_list list) { return vfscanf(real(f), format, list); }
int bionic_vfwprintf(FILE *f, const wchar_t *format, va_list list) { return vfwprintf(real(f), format, list); }
int bionic_vfprintf(FILE *f, const char *format, va_list list) { return vfprintf(real(f), format, list); }
int bionic_fprintf(FILE *f, const char *format, ...)
{
	va_list list;
	int result;

	va_start(list, format);
	result = vfprintf(real(f), format, list);
	va_end(list);
	return result;
}

/* ---- functions whose size was known when the library was compiled ---- */

static size_t fits(size_t size, size_t room, const char *function)
{
	if (size > room) {
		fprintf(stderr, "%s: %zu bytes, where %zu are\n", function, size, room);
		abort();
	}
	return size;
}
#define FITS(size, room) fits(size, room, __func__ + 7)

void *bionic___memcpy_chk(void *to, const void *from, size_t size, size_t room) { return memcpy(to, from, FITS(size, room)); }
void *bionic___memmove_chk(void *to, const void *from, size_t size, size_t room) { return memmove(to, from, FITS(size, room)); }
void *bionic___memset_chk(void *to, int byte, size_t size, size_t room) { return memset(to, byte, FITS(size, room)); }
char *bionic___strcpy_chk(char *to, const char *from, size_t room) { return memcpy(to, from, FITS(strlen(from) + 1, room)); }
char *bionic___strcat_chk(char *to, const char *from, size_t room) { FITS(strlen(to) + strlen(from) + 1, room); return strcat(to, from); }
char *bionic___strncpy_chk(char *to, const char *from, size_t size, size_t room) { return strncpy(to, from, FITS(size, room)); }
char *bionic___strncpy_chk2(char *to, const char *from, size_t size, size_t room, size_t length) { return strncpy(to, from, FITS(size, room)); }
char *bionic___strncat_chk(char *to, const char *from, size_t size, size_t room) { FITS(strlen(to) + strnlen(from, size) + 1, room); return strncat(to, from, size); }
size_t bionic___strlcpy_chk(char *to, const char *from, size_t size, size_t room) { return strlcpy(to, from, FITS(size, room)); }
size_t bionic___strlen_chk(const char *text, size_t room) { size_t length = strlen(text); FITS(length + 1, room); return length; }
char *bionic___strchr_chk(const char *text, int c, size_t room) { return strchr(text, c); }
char *bionic___strrchr_chk(const char *text, int c, size_t room) { return strrchr(text, c); }
int bionic___vsnprintf_chk(char *to, size_t size, int flags, size_t room, const char *format, va_list list) { return vsnprintf(to, FITS(size, room), format, list); }
int bionic___vsprintf_chk(char *to, int flags, size_t room, const char *format, va_list list) { return vsnprintf(to, room > INT32_MAX ? INT32_MAX : room, format, list); }
ssize_t bionic___read_chk(int file, void *to, size_t size, size_t room) { return read(file, to, FITS(size, room)); }
ssize_t bionic___write_chk(int file, const void *from, size_t size, size_t room) { return write(file, from, FITS(size, room)); }
void bionic___FD_SET_chk(int file, fd_set *set, size_t room) { FD_SET(file, set); }
void bionic___FD_CLR_chk(int file, fd_set *set, size_t room) { FD_CLR(file, set); }
int bionic___FD_ISSET_chk(int file, const fd_set *set, size_t room) { return FD_ISSET(file, set); }
