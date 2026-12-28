// The few bionic functions that the Android layer's libc lacks.
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>
#undef openat64
#undef fallocate64
#undef fstatat64
#undef fstatfs64
#undef fstatvfs64
#undef posix_fadvise64
#undef mkstemp64
int openat64(int d, const char* p, int f, ...) { va_list a; va_start(a, f); int m = va_arg(a, int); va_end(a); return openat(d, p, f, m); }
int fallocate64(int f, int m, off_t o, off_t l) { return fallocate(f, m, o, l); }
int fstatat64(int d, const char* p, struct stat* s, int f) { return fstatat(d, p, s, f); }
int fstatfs64(int f, struct statfs* s) { return fstatfs(f, s); }
int fstatvfs64(int f, struct statvfs* s) { return fstatvfs(f, s); }
int posix_fadvise64(int f, off_t o, off_t l, int a) { return posix_fadvise(f, o, l, a); }
int mkstemp64(char* t) { return mkstemp(t); }
int __register_atfork(void (*a)(void), void (*b)(void), void (*c)(void), void* d) { return pthread_atfork(a, b, c); }
void arc4random_buf(void* b, size_t n) { char* p = b; while (n) { size_t k = n > 256 ? 256 : n; getentropy(p, k); p += k; n -= k; } }
const char* getprogname(void) { return "stremio"; }
void __assert(const char* f, int l, const char* m) { __assert_fail(m, f, l, ""); }
size_t __strlcpy_chk(char* d, const char* s, size_t n, size_t x) { return strlcpy(d, s, n); }
char* __strncat_chk(char* d, const char* s, size_t n, size_t x) { return strncat(d, s, n); }
struct dtor { void (*f)(void*); void* o; struct dtor* next; };
static pthread_key_t key; static pthread_once_t once = PTHREAD_ONCE_INIT;
static void run(void* p) { for (struct dtor* d = p; d;) { struct dtor* n = d->next; d->f(d->o); free(d); d = n; } }
static void make(void) { pthread_key_create(&key, run); }
int __cxa_thread_atexit_impl(void (*f)(void*), void* o, void* h) { pthread_once(&once, make); struct dtor* d = malloc(sizeof *d); if (!d) return -1; d->f = f; d->o = o; d->next = pthread_getspecific(key); return pthread_setspecific(key, d); }
/* Node and Rust install their own handlers for memory faults. The Android
 * runtime needs its own: it turns such faults into NullPointerException. */
#include <signal.h>
#include <dlfcn.h>
struct bionic_sa { int flags; void* handler; unsigned long mask; void* restorer; };
static int kept(int s) { return s == SIGSEGV || s == SIGBUS || s == SIGILL || s == SIGFPE || s == SIGTRAP; }
int bionic_sigaction(int s, const void* a, void* o) {
  static int (*real)(int, const void*, void*);
  if (!real) { void* h = dlopen("libc_bio.so.0", RTLD_NOW); real = h ? dlsym(h, "bionic_sigaction") : 0; if (!real) real = (void*)sigaction; }
  if (kept(s) && a) { if (o) memset(o, 0, sizeof(struct bionic_sa)); return 0; }
  return real(s, a, o);
}
int bionic_sigaction64(int s, const void* a, void* o) { return bionic_sigaction(s, a, o); }
void* bionic_signal(int s, void* h) { return kept(s) ? 0 : (void*)signal(s, h); }
/* libc_bio hides HOME, since an app on Android starts without it. One that the
 * app sets itself has to be seen: VLC does so for the folder of its fonts' list. */
static const char* own_home;
__attribute__((constructor)) static void note_home(void) { own_home = getenv("HOME"); }
char* bionic_getenv(const char* name) {
  static char* (*real)(const char*);
  char* home = strcmp(name, "HOME") ? 0 : getenv("HOME");
  if (!strcmp(name, "FONTCONFIG_FILE")) return "/etc/fonts/players.conf";  // VLC and MPV bring a fontconfig of their own
  if (home && home != own_home) return home;
  if (!real) real = dlsym(dlopen("libc_bio.so.0", RTLD_NOW), "bionic_getenv");
  return real(name);
}
/* musl frees the list of variables when it grows, and a text when another takes its place, also under a thread that reads them: Stremio's
 * core asks for TMPDIR while the app sets a few. So what was in use stays where it is. */
extern char** environ;
int setenv(const char* name, const char* value, int overwrite) {
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  size_t length = name ? strlen(name) : 0, n = 0; char *text, **list, **longer; int result = 0;
  if (!length || strchr(name, '=')) { errno = EINVAL; return -1; }
  pthread_mutex_lock(&lock);
  for (list = environ; list && list[n] && (strncmp(list[n], name, length) || list[n][length] != '='); n++);
  if (!list || !list[n]) {
    longer = malloc((n + 2) * sizeof *longer);
    if (!longer || asprintf(&text, "%s=%s", name, value) < 0) { free(longer); result = -1; }
    else { if (n) memcpy(longer, list, n * sizeof *longer); longer[n] = text; longer[n + 1] = 0; __atomic_store_n(&environ, longer, __ATOMIC_RELEASE); }
  } else if (overwrite) {
    if (asprintf(&text, "%s=%s", name, value) < 0) result = -1;
    else __atomic_store_n(&list[n], text, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&lock);
  return result;
}
/* The flags and errors of name look-ups have other numbers on Android, which
 * libc_bio passes on as they are: Node ends the program at an error it does not
 * know, so at every name that could not be looked up. */
#include <netdb.h>
static int with_flags(int flags, const int (*map)[2], int n) { int to = 0; for (int i = 0; i < n; i++) if (flags & map[i][0]) to |= map[i][1]; return to; }
static int gai_error(int e) {
  static const int map[][2] = { { EAI_BADFLAGS, 3 }, { EAI_NONAME, 8 }, { EAI_AGAIN, 2 }, { EAI_FAIL, 4 }, { EAI_NODATA, 7 }, { EAI_FAMILY, 5 },
    { EAI_SOCKTYPE, 10 }, { EAI_SERVICE, 9 }, { EAI_ADDRFAMILY, 1 }, { EAI_MEMORY, 6 }, { EAI_SYSTEM, 11 }, { EAI_OVERFLOW, 14 } };
  if (!e) return 0;
  for (int i = 0; i < sizeof map / sizeof *map; i++) if (map[i][0] == e) return map[i][1];
  return 4;
}
int bionic_getaddrinfo(const char* host, const char* service, const void* hints, void** res) {
  static int (*real)(const char*, const char*, const void*, void**);
  static const int map[][2] = { { 1, AI_PASSIVE }, { 2, AI_CANONNAME }, { 4, AI_NUMERICHOST }, { 8, AI_NUMERICSERV }, { 0x100, AI_ALL }, { 0x400, AI_ADDRCONFIG }, { 0x800, AI_V4MAPPED } };
  char copy[sizeof(struct addrinfo)];
  if (!real) real = dlsym(dlopen("libc_bio.so.0", RTLD_NOW), "bionic_getaddrinfo");
  if (hints) { memcpy(copy, hints, sizeof copy); *(int*)copy = with_flags(*(int*)copy, map, 7); hints = copy; }  // ai_flags comes first
  return gai_error(real(host, service, hints, res));
}
int bionic_getnameinfo(const struct sockaddr* a, socklen_t n, char* host, size_t hosts, char* service, size_t services, int flags) {
  static const int map[][2] = { { 1, NI_NOFQDN }, { 2, NI_NUMERICHOST }, { 4, NI_NAMEREQD }, { 8, NI_NUMERICSERV }, { 0x10, NI_DGRAM } };
  return gai_error(getnameinfo(a, n, host, hosts, service, services, with_flags(flags, map, 5)));
}
const char* bionic_gai_strerror(int e) {
  static const char* const text[] = { "Success", "Address family for hostname not supported", "Temporary failure in name resolution", "Invalid value for ai_flags",
    "Non-recoverable failure in name resolution", "ai_family not supported", "Memory allocation failure", "No address associated with hostname",
    "Name or service not known", "Servname not supported for ai_socktype", "ai_socktype not supported", "System error", "Invalid value for hints",
    "Resolved protocol is unknown", "Argument buffer overflow" };
  return e >= 0 && e < sizeof text / sizeof *text ? text[e] : "Unknown error";
}
