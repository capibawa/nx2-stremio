/*
 * picture - a video shown behind the window.
 *
 * A player whose window is a picture the processor draws (wl.c) would have to
 * draw all of the window again for every picture of a video. Instead the video
 * is given to the host as it was decoded and the window has a hole where it
 * shows: the host scales it and turns it into colours while it puts the
 * screen together (host_present()), on the graphics chip where it has one.
 *
 * Players do not give the pictures of a film at an even pace, so the finished
 * ones wait here until pace.c wants them on the screen.
 */
#include <stdlib.h>
#include <string.h>
#include "gx.h"
#include "pace.h"
#include "picture.h"

/* 50 ms of 60 pictures a second: longer than any is made to wait. */
enum { WAITING = 3 };

/* The one on the screen, those that wait in the order they came, and then
 * those whose memory is free to be used again. */
static struct picture pictures[1 + WAITING];
static int have, waiting;
static int place[4];                    /* left, top, right, bottom */
static int moved;                       /* since picture_take() */
static unsigned missed;                 /* pictures never on the screen */
static struct host_lock *lock;          /* all of the above */

/* One of `pictures` is not needed any more. */
static void put_last(int i)
{
	struct picture p = pictures[i];

	memmove(&pictures[i], &pictures[i + 1], (WAITING - i) * sizeof(p));
	pictures[WAITING] = p;
}

/* What the player gives: said every five seconds. */
static void count_picture(const struct picture *p, uint64_t now)
{
	static uint64_t since, before;
	static unsigned count;
	static uint64_t longest;

	if (now - before > 5000000000ULL) {   /* paused, or another video */
		since = before = now;
		count = missed = longest = 0;
		return;
	}
	count++;
	if (now - before > longest)
		longest = now - before;
	before = now;
	if (now - since < 5000000000ULL)
		return;
	host_log("gx: picture: %u pictures of %dx%d in %lu ms, %u of them never on the screen, longest wait %lu ms\n", count,
		 p->width, p->height, (unsigned long)((now - since) / 1000000), missed, (unsigned long)(longest / 1000000));
	since = now;
	count = missed = longest = 0;
}

typedef uint16_t wide __attribute__((vector_size(16), aligned(2), may_alias));
typedef uint8_t narrow __attribute__((vector_size(8), aligned(1), may_alias));

static inline narrow in_8_bits(const uint16_t *from, const wide *more, int shift)
{
	wide v = (*(const wide *)from + *more) >> shift;

	return __builtin_convertvector(v - (v >> 8), narrow);   /* 256 is 255 */
}

/* What more than 8 bits lose is spread over four neighbours, by 0 to 3
 * quarters added to each: a picture of 4K shown at half its size has all of it
 * back, and elsewhere a dark sky does not fall into steps. */
void picture_row(uint8_t *to, const uint8_t *from, int count, int step, int bits, int row)
{
	const uint16_t *numbers = (const uint16_t *)from;
	int shift = bits - 8, x = 0;
	uint16_t even = (row & 1 ? 3 : 0) << shift >> 2, odd = (row & 1 ? 1 : 2) << shift >> 2;
	const wide more = { even, odd, even, odd, even, odd, even, odd };

	if (bits == 8 && step == 1) {
		memcpy(to, from, count);
		return;
	}
	/* 300 million numbers a second in a film of 4K: sixteen at once. */
	for (; step == 1 && x <= count - 16; x += 16) {
		*(narrow *)(to + x) = in_8_bits(numbers + x, &more, shift);
		*(narrow *)(to + x + 8) = in_8_bits(numbers + x + 8, &more, shift);
	}
	for (; x < count; x++) {
		int v = bits == 8 ? from[x * step] : (numbers[x * step] + (x & 1 ? odd : even)) >> shift;

		to[x] = v > 255 ? 255 : v;
	}
}

/* U and V in turns. */
static void pair_rows(uint8_t *to, const uint8_t *u, const uint8_t *v, int count)
{
	int x = 0;

	for (; x + 8 <= count; x += 8)
		*(wide *)(to + 2 * x) = __builtin_convertvector(*(const narrow *)(u + x), wide) |
					__builtin_convertvector(*(const narrow *)(v + x), wide) << 8;
	for (; x < count; x++) {
		to[2 * x] = u[x];
		to[2 * x + 1] = v[x];
	}
}

static uint64_t last_came;

uint64_t picture_time(void)
{
	return __atomic_load_n(&last_came, __ATOMIC_RELAXED);
}

long picture_show(const struct gx_picture *in, int bits, const struct dovi *dovi, int turned)
{
	static struct picture written;
	static unsigned serial;
	struct picture *p = &written, unused;
	uint64_t now = host_now_ns();
	int width = in->width & ~1, height = in->height & ~1;
	uint32_t size = (uint32_t)width * height * 3 / 2;
	uint8_t *uv;

	if (in->width < 2 || in->height < 2 || in->width > 8192 || in->height > 8192)
		return -1;
	if (size > p->room) {
		free(p->y);
		p->y = malloc(size);
		p->room = p->y ? size : 0;
		if (!p->y)
			return -1;
	}
	for (int row = 0; row < height; row++)
		picture_row(p->y + (size_t)row * width, in->y + (size_t)row * in->y_stride, width, 1, bits, row);
	uv = p->y + (size_t)width * height;
	for (int row = 0; row < height / 2; row++, uv += width) {
		const uint8_t *u = in->u + (size_t)row * in->uv_stride, *v = in->v + (size_t)row * in->uv_stride;
		uint8_t us[4096], vs[4096];   /* half of the widest */

		if (bits == 8 && in->uv_step == 2 && v == u + 1) {
			memcpy(uv, u, width);
			continue;
		}
		if (bits > 8 || in->uv_step > 1) {
			picture_row(us, u, width / 2, in->uv_step, bits, row);
			picture_row(vs, v, width / 2, in->uv_step, bits, row);
			u = us;
			v = vs;
		}
		pair_rows(uv, u, v, width / 2);
	}
	p->width = width;
	p->height = height;
	p->turned = turned;
	p->colours = in->colours;
	/* As players do when the video does not say. A film in HD may have few
	 * rows: 1280 x 536. */
	if (p->colours.space == 0 || p->colours.space == 2)
		p->colours.space = width >= 1280 || height > 576 ? GX_BT709 : GX_BT601;
	p->has_dovi = dovi != NULL;
	if (dovi)
		p->dovi = *dovi;
	p->serial = ++serial;
	p->due = pace_picture(now);
	__atomic_store_n(&last_came, now, __ATOMIC_RELAXED);
	host_lock_acquire(host_lock_once(&lock));
	count_picture(p, now);
	if (waiting == WAITING) {
		put_last(1);
		waiting--;
		missed++;
	}
	unused = pictures[++waiting];
	pictures[waiting] = written;
	written = unused;
	host_lock_release(lock);
	return 0;
}

long gx_picture_show(const struct gx_picture *in)
{
	return picture_show(in, 8, NULL, 0);
}

void gx_picture_place(long left, long top, long right, long bottom)
{
	host_lock_acquire(host_lock_once(&lock));
	place[0] = left;
	place[1] = top;
	place[2] = right;
	place[3] = bottom;
	moved |= have;
	if (left >= right || top >= bottom)
		have = waiting = 0;
	host_lock_release(lock);
}

int picture_placed(void)
{
	int placed;

	host_lock_acquire(host_lock_once(&lock));
	placed = place[0] < place[2] && place[1] < place[3];
	host_lock_release(lock);
	return placed;
}

uint64_t picture_due(void)
{
	uint64_t due, again;

	host_lock_acquire(host_lock_once(&lock));
	due = moved ? 0 : waiting ? pictures[1].due : UINT64_MAX;
	again = have ? pace_again() : UINT64_MAX;
	host_lock_release(lock);
	return due < again ? due : again;
}

const struct picture *picture_take(void)
{
	/* One that is due in a moment would need the screen put together again
	 * right after this. */
	uint64_t by = host_now_ns() + 4000000;
	struct picture *p = NULL;
	int fresh = 0;

	host_lock_acquire(host_lock_once(&lock));
	for (int first = 1; waiting && pictures[1].due <= by; first = 0) {
		put_last(0);
		waiting--;
		have = fresh = 1;
		missed += !first;
	}
	moved = 0;
	if (have && place[0] < place[2] && place[1] < place[3]) {
		p = &pictures[0];
		p->left = place[0];
		p->top = place[1];
		p->right = place[2];
		p->bottom = place[3];
		pace_taken(fresh);
	}
	host_lock_release(lock);
	return p;
}

void *picture_symbol(const char *name)
{
	return !strcmp(name, "gx_picture_show") ? (void *)gx_picture_show :
	       !strcmp(name, "gx_picture_place") ? (void *)gx_picture_place : NULL;
}
