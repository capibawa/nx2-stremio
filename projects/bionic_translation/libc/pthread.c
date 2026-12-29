/*
 * libpthread_bio: what Android's own libraries take for its pthread. In place
 * of the one of bionic_translation, which keeps a page for every
 * lock, made when it is first used, and asks the kernel at each use whether it
 * is there.
 * Two threads that use a lock first at the same time got a page each and both
 * had the lock. musl's structures fit into Android's, and zeros are a new one
 * in both, so they are used where they are.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <string.h>
#include <semaphore.h>
#include <time.h>
_Static_assert(sizeof(pthread_mutex_t) == 40 && sizeof(pthread_cond_t) == 48 && sizeof(pthread_rwlock_t) == 56 && sizeof(pthread_attr_t) == 56 &&
  sizeof(pthread_mutexattr_t) <= 8 && sizeof(pthread_condattr_t) <= 8 && sizeof(struct __ptcb) == 24, "as large as Android's");
/* Android's PTHREAD_RECURSIVE_ and PTHREAD_ERRORCHECK_MUTEX_INITIALIZER have the kind in other bits. */
static pthread_mutex_t* kind(pthread_mutex_t* m) {
  int* type = &m->__u.__i[0], was = __atomic_load_n(type, __ATOMIC_RELAXED);
  if (was & 0xc000) __atomic_store_n(type, was >> 14, __ATOMIC_RELAXED);
  return m;
}
int bionic_pthread_mutex_init(pthread_mutex_t* m, const pthread_mutexattr_t* a) { return pthread_mutex_init(m, a); }
int bionic_pthread_mutex_destroy(pthread_mutex_t* m) { return pthread_mutex_destroy(m); }
int bionic_pthread_mutex_lock(pthread_mutex_t* m) { return pthread_mutex_lock(kind(m)); }
int bionic_pthread_mutex_trylock(pthread_mutex_t* m) { return pthread_mutex_trylock(kind(m)); }
int bionic_pthread_mutex_unlock(pthread_mutex_t* m) { return pthread_mutex_unlock(kind(m)); }
int bionic_pthread_mutexattr_init(pthread_mutexattr_t* a) { return pthread_mutexattr_init(a); }
int bionic_pthread_mutexattr_destroy(pthread_mutexattr_t* a) { return pthread_mutexattr_destroy(a); }
int bionic_pthread_mutexattr_settype(pthread_mutexattr_t* a, int t) { return pthread_mutexattr_settype(a, t); }
int bionic_pthread_cond_init(pthread_cond_t* c, const pthread_condattr_t* a) { return pthread_cond_init(c, a); }
int bionic_pthread_cond_destroy(pthread_cond_t* c) { return pthread_cond_destroy(c); }
int bionic_pthread_cond_signal(pthread_cond_t* c) { return pthread_cond_signal(c); }
int bionic_pthread_cond_broadcast(pthread_cond_t* c) { return pthread_cond_broadcast(c); }
int bionic_pthread_cond_wait(pthread_cond_t* c, pthread_mutex_t* m) { return pthread_cond_wait(c, kind(m)); }
int bionic_pthread_cond_timedwait(pthread_cond_t* c, pthread_mutex_t* m, const struct timespec* t) { return pthread_cond_timedwait(c, kind(m), t); }
/* musl knows only the condition's own clock (_c_clock): the time that is left, by that one. */
static int wait_for(pthread_cond_t* c, pthread_mutex_t* m, long long ns) {
  struct timespec t;
  clock_gettime(c->__u.__i[4], &t);
  ns += t.tv_nsec;
  t.tv_sec += ns / 1000000000; t.tv_nsec = ns % 1000000000;
  if (t.tv_nsec < 0) { t.tv_nsec += 1000000000; t.tv_sec--; }
  return pthread_cond_timedwait(c, kind(m), &t);
}
int bionic_pthread_cond_clockwait(pthread_cond_t* c, pthread_mutex_t* m, clockid_t clock, const struct timespec* t) {
  struct timespec now;
  if (clock == c->__u.__i[4]) return pthread_cond_timedwait(c, kind(m), t);
  clock_gettime(clock, &now);
  long long s = (long long)t->tv_sec - now.tv_sec;
  return wait_for(c, m, (s > 1000000000 ? 1000000000 : s) * 1000000000 + t->tv_nsec - now.tv_nsec);
}
int bionic_pthread_cond_timedwait_relative_np(pthread_cond_t* c, pthread_mutex_t* m, const struct timespec* t) { return wait_for(c, m, (t->tv_sec > 1000000000 ? 1000000000 : t->tv_sec) * 1000000000LL + t->tv_nsec); }
int bionic_pthread_cond_timedwait_monotonic_np(pthread_cond_t* c, pthread_mutex_t* m, const struct timespec* t) { return bionic_pthread_cond_clockwait(c, m, CLOCK_MONOTONIC, t); }
int bionic_pthread_cond_timedwait_monotonic(pthread_cond_t* c, pthread_mutex_t* m, const struct timespec* t) { return bionic_pthread_cond_clockwait(c, m, CLOCK_MONOTONIC, t); }
int bionic_pthread_condattr_init(pthread_condattr_t* a) { return pthread_condattr_init(a); }
int bionic_pthread_condattr_destroy(pthread_condattr_t* a) { return pthread_condattr_destroy(a); }
int bionic_pthread_condattr_setclock(pthread_condattr_t* a, clockid_t c) { return pthread_condattr_setclock(a, c); }
int bionic_pthread_rwlock_init(pthread_rwlock_t* l, const pthread_rwlockattr_t* a) { return pthread_rwlock_init(l, a); }
int bionic_pthread_rwlock_destroy(pthread_rwlock_t* l) { return pthread_rwlock_destroy(l); }
int bionic_pthread_rwlock_rdlock(pthread_rwlock_t* l) { return pthread_rwlock_rdlock(l); }
int bionic_pthread_rwlock_wrlock(pthread_rwlock_t* l) { return pthread_rwlock_wrlock(l); }
int bionic_pthread_rwlock_unlock(pthread_rwlock_t* l) { return pthread_rwlock_unlock(l); }
/* Android's has room for four ints; musl uses the first three. */
int bionic_sem_init(int* s, int shared, unsigned value) { sem_t t; int r = sem_init(&t, shared, value); if (!r) memcpy(s, &t, 3 * sizeof(int)); return r; }
int bionic_sem_destroy(int* s) { return 0; }
int bionic_sem_post(int* s) { return sem_post((sem_t*)s); }
int bionic_sem_wait(int* s) { return sem_wait((sem_t*)s); }
int bionic_sem_trywait(int* s) { return sem_trywait((sem_t*)s); }
int bionic_sem_timedwait(int* s, const struct timespec* t) { return sem_timedwait((sem_t*)s, t); }
/* Android's threads have 1 MB of stack, musl's 128 KB. */
int bionic_pthread_attr_init(pthread_attr_t* a) { pthread_attr_init(a); return pthread_attr_setstacksize(a, 1 << 20); }
int bionic_pthread_attr_destroy(pthread_attr_t* a) { return pthread_attr_destroy(a); }
int bionic_pthread_attr_setstacksize(pthread_attr_t* a, size_t n) { return n < 16384 ? EINVAL : pthread_attr_setstacksize(a, n); }
int bionic_pthread_attr_getstacksize(const pthread_attr_t* a, size_t* n) { return pthread_attr_getstacksize(a, n); }
int bionic_pthread_attr_getstack(const pthread_attr_t* a, void** p, size_t* n) { return pthread_attr_getstack(a, p, n); }
int bionic_pthread_attr_setdetachstate(pthread_attr_t* a, int s) { return pthread_attr_setdetachstate(a, s); }
int bionic_pthread_attr_getdetachstate(const pthread_attr_t* a, int* s) { return pthread_attr_getdetachstate(a, s); }
int bionic_pthread_attr_setschedpolicy(pthread_attr_t* a, int p) { return pthread_attr_setschedpolicy(a, p); }
int bionic_pthread_attr_getschedpolicy(const pthread_attr_t* a, int* p) { return pthread_attr_getschedpolicy(a, p); }
int bionic_pthread_attr_setschedparam(pthread_attr_t* a, const struct sched_param* p) { return pthread_attr_setschedparam(a, p); }
int bionic_pthread_attr_getschedparam(const pthread_attr_t* a, struct sched_param* p) { return pthread_attr_getschedparam(a, p); }
int bionic_pthread_getattr_np(pthread_t t, pthread_attr_t* a) { return pthread_getattr_np(t, a); }
int bionic_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* x) {
  pthread_attr_t mine;
  if (!a) { bionic_pthread_attr_init(&mine); a = &mine; }
  return pthread_create(t, a, f, x);
}
void bionic___pthread_cleanup_push(struct __ptcb* c, void (*f)(void*), void* x) { _pthread_cleanup_push(c, f, x); }
void bionic___pthread_cleanup_pop(struct __ptcb* c, int run) { _pthread_cleanup_pop(c, run); }
int bionic_pthread_atfork(void (*a)(void), void (*b)(void), void (*c)(void)) { return pthread_atfork(a, b, c); }
