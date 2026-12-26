/*
 * queue - picture.c with one thread that gives pictures and one that shows
 * them: each comes out whole, stays so while it is shown, and never after a
 * newer one; none is lost while the showing thread keeps up.
 *
 *   gcc -g -fsanitize=thread -o queue queue.c ../../gxsrc/gx/pace.c -lpthread -lm && ./queue
 */
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "../../gxsrc/gx/picture.c"

enum { PICTURES = 300, WIDTH = 64, HEIGHT = 36 };

struct host_lock { pthread_mutex_t m; };
struct host_lock *host_lock_new(void)
{
	struct host_lock *l = malloc(sizeof(*l));

	pthread_mutex_init(&l->m, NULL);
	return l;
}
void host_lock_acquire(struct host_lock *l) { pthread_mutex_lock(&l->m); }
void host_lock_release(struct host_lock *l) { pthread_mutex_unlock(&l->m); }
void host_log(const char *fmt, ...) { (void)fmt; }
uint64_t host_now_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000ULL + t.tv_nsec;
}

static int done;

/* 100 pictures a second, each of one value; some are larger than those before. */
static void *give(void *arg)
{
	static uint8_t pixels[4 * WIDTH * HEIGHT];
	static uint8_t value;

	for (int i = 1; i <= PICTURES; i++) {
		int width = i % 7 ? WIDTH : 2 * WIDTH, height = i % 11 ? HEIGHT : 2 * HEIGHT;
		struct gx_picture in = {
			.y = pixels, .u = pixels, .v = pixels, .y_stride = width, .uv_stride = width / 2, .uv_step = 1,
			.width = width, .height = height,
		};

		memset(pixels, ++value, sizeof(pixels));
		gx_picture_show(&in);
		usleep(10000);
	}
	__atomic_store_n(&done, 1, __ATOMIC_RELEASE);
	return arg;
}

/* The serial number of a picture that is whole, or -1. */
static int read_picture(const struct picture *p)
{
	for (int i = 0; i < p->width * p->height * 3 / 2; i++)
		if (p->y[i] != (p->serial & 255))
			return -1;
	return p->serial;
}

static int run(int slow)
{
	pthread_t thread;
	int last = 0, shown = 0, bad = 0, base = -1;

	done = 0;
	gx_picture_place(0, 0, 100, 100);
	pthread_create(&thread, NULL, give, NULL);
	while (!__atomic_load_n(&done, __ATOMIC_ACQUIRE) || picture_due() != UINT64_MAX) {
		const struct picture *p;
		int serial;

		usleep(100);
		if (picture_due() > host_now_ns() || !(p = picture_take()))
			continue;
		if (base < 0)
			base = p->serial - 1;
		serial = read_picture(p);
		usleep(slow);
		bad += serial < 0 || serial != read_picture(p) || serial <= last;
		last = serial;
		shown++;
	}
	pthread_join(thread, NULL);
	printf("%s: %d of %d shown, %d bad\n", slow > 5000 ? "slow" : "quick", shown, PICTURES, bad);
	/* A slow one has to leave some out, a quick one only a few when this
	 * machine halts it, and both show the last. */
	bad += last != base + PICTURES || (slow > 5000 ? shown > PICTURES / 2 : shown < PICTURES * 19 / 20);
	gx_picture_place(0, 0, 0, 0);
	bad += picture_take() != NULL || waiting;
	return bad;
}

int main(void)
{
	int bad = run(100) + run(40000);

	printf("%s\n", bad ? "FAIL" : "PASS");
	return !!bad;
}
