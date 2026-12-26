/* t LIBRARY: Android's locks as libpthread_bio has them: used first by four threads at once, and what else apps do with them */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
static void *lib;
#define F(ret, name, ...) static ret (*name)(__VA_ARGS__)
F(int, m_lock, void *); F(int, m_unlock, void *); F(int, m_try, void *); F(int, m_destroy, void *);
F(int, c_wait, void *, void *); F(int, c_signal, void *); F(int, c_timed, void *, void *, const struct timespec *);
F(int, c_clock, void *, void *, clockid_t, const struct timespec *);
F(int, r_rd, void *); F(int, r_wr, void *); F(int, r_un, void *);
F(int, s_init, void *, int, unsigned); F(int, s_post, void *); F(int, s_wait, void *); F(int, s_try, void *);
F(int, create, pthread_t *, void *, void *(*)(void *), void *);
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("wrong: %s\n", #x); } } while (0)
enum { THREADS = 4, ROUNDS = 1500 };
static int locks[ROUNDS][10];
static pthread_barrier_t start;
static int inside, broken;
static void *first(void *x)
{
	for (int i = 0; i < ROUNDS; i++) {
		pthread_barrier_wait(&start);
		m_lock(locks[i]);
		if (__atomic_add_fetch(&inside, 1, __ATOMIC_SEQ_CST) != 1) __atomic_add_fetch(&broken, 1, __ATOMIC_SEQ_CST);
		for (volatile int k = 0; k < 2000; k++);
		__atomic_sub_fetch(&inside, 1, __ATOMIC_SEQ_CST);
		m_unlock(locks[i]);
	}
	return 0;
}
static int lock[10], cond[12], sem[4], canary = 0x5a5a5a5a, rw[14], go;
static size_t stack;
static void *second(void *x)
{
	pthread_attr_t a;
	pthread_getattr_np(pthread_self(), &a); pthread_attr_getstacksize(&a, &stack);
	m_lock(lock); go = 1; c_signal(cond); m_unlock(lock); s_post(sem);
	return 0;
}
static double seconds(clockid_t c) { struct timespec t; clock_gettime(c, &t); return t.tv_sec + t.tv_nsec / 1e9; }
int main(int argc, char **argv)
{
	pthread_t t[THREADS];
	int recursive[10] = { 0x4000 }, check[10] = { 0x8000 };
	struct timespec when;
	double before;
	lib = dlopen(argv[1], RTLD_NOW);
	if (!lib) { puts(dlerror()); return 2; }
#define G(f, n) if (!(f = dlsym(lib, "bionic_" n))) return printf("no %s\n", n), 2
	G(m_lock, "pthread_mutex_lock"); G(m_unlock, "pthread_mutex_unlock"); G(m_try, "pthread_mutex_trylock"); G(m_destroy, "pthread_mutex_destroy");
	G(c_wait, "pthread_cond_wait"); G(c_signal, "pthread_cond_signal"); G(c_timed, "pthread_cond_timedwait"); G(c_clock, "pthread_cond_clockwait");
	G(r_rd, "pthread_rwlock_rdlock"); G(r_wr, "pthread_rwlock_wrlock"); G(r_un, "pthread_rwlock_unlock");
	G(s_init, "sem_init"); G(s_post, "sem_post"); G(s_wait, "sem_wait"); G(s_try, "sem_trywait"); G(create, "pthread_create");
	CHECK(!m_lock(recursive) && !m_lock(recursive) && !m_unlock(recursive) && !m_unlock(recursive));
	CHECK(!m_lock(check) && m_lock(check) == EDEADLK && !m_unlock(check) && m_unlock(check) == EPERM);
	CHECK(!m_lock(lock) && m_try(lock) == EBUSY && !m_unlock(lock));
	CHECK(!r_rd(rw) && !r_rd(rw) && !r_un(rw) && !r_un(rw) && !r_wr(rw) && !r_un(rw));
	CHECK(!s_init(sem, 0, 1) && !s_try(sem) && s_try(sem) && canary == 0x5a5a5a5a);
	create(&t[0], NULL, second, NULL);
	m_lock(lock); while (!go) c_wait(cond, lock); m_unlock(lock); s_wait(sem); pthread_join(t[0], 0);
	printf("stack of a thread: %zu KB\n", stack >> 10);
	for (int c = argc > 2 ? 2 : 0; c < 2; c++) {	/* a second argument: without this, where the old one hangs */
		clockid_t clock = c ? CLOCK_MONOTONIC : CLOCK_REALTIME;
		clock_gettime(clock, &when); when.tv_sec++; before = seconds(CLOCK_MONOTONIC);
		m_lock(lock); CHECK(c_clock(cond, lock, clock, &when) == ETIMEDOUT); m_unlock(lock);
		before = seconds(CLOCK_MONOTONIC) - before; CHECK(before > 0.98 && before < 1.3);
	}
	before = seconds(CLOCK_MONOTONIC); for (int i = 0; i < 20000; i++) { m_lock(lock); m_unlock(lock); }
	printf("a lock and unlock: %.2f us\n", (seconds(CLOCK_MONOTONIC) - before) / 20000 * 1e6);
	pthread_barrier_init(&start, 0, THREADS);
	for (int i = 0; i < THREADS; i++) pthread_create(&t[i], 0, first, 0);
	for (int i = 0; i < THREADS; i++) pthread_join(t[i], 0);
	printf("two threads inside one lock: %d times in %d locks\n", broken, ROUNDS);
	return bad || broken;
}
