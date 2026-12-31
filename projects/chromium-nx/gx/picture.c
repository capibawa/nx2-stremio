/* Changed in December 2026 to run Stremio on the Switch 2. */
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
#ifdef __aarch64__
#include <arm_neon.h>
#endif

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
	if (now - before > 300000000)          /* a jump, or it waits for the network */
		host_log("gx: picture: none for %lu ms\n", (unsigned long)((now - before) / 1000000));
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

/* What more than 8 bits lose is spread over four neighbours, by 0 to 3
 * quarters added to each: a picture of 4K shown at half its size has all of it
 * back, and elsewhere a dark sky does not fall into steps. These are for
 * 16 bits, of which the upper 8 are taken: for a row, and for the next. */
static const uint16_t quarters[2][8] = {
	{ 0, 128, 0, 128, 0, 128, 0, 128 }, { 192, 64, 192, 64, 192, 64, 192, 64 },
};

static inline uint8_t in_8_bits(const uint8_t *from, int at, int bits, int more)
{
	int number = bits > 8 ? ((const uint16_t *)from)[at] : from[at];
	int v = ((number << (16 - bits)) + more) >> 8;

	return v > 255 ? 255 : v;
}

#ifdef __aarch64__
/* What in_8_bits() gives, for eight at once and in the upper byte of each: a
 * film of 4K has 300 million a second. */
static inline uint8x16_t eight(const uint8_t *from, int at, int bits, const uint16_t *more)
{
	uint16x8_t numbers = bits > 8 ? vld1q_u16((const uint16_t *)from + at) : vmovl_u8(vld1_u8(from + at));

	return vreinterpretq_u8_u16(vqaddq_u16(vqshlq_u16(numbers, vdupq_n_s16(16 - bits)), vld1q_u16(more)));
}
#endif

void picture_row(uint8_t *to, const uint8_t *from, int count, int step, int bits, int row)
{
	const uint16_t *more = quarters[row & 1];
	int x = 0;

	if (bits == 8 && step == 1) {
		memcpy(to, from, count);
		return;
	}
#ifdef __aarch64__
	for (; step == 1 && x <= count - 16; x += 16)
		vst1q_u8(to + x, vuzp2q_u8(eight(from, x, bits, more), eight(from, x + 8, bits, more)));
#endif
	for (; x < count; x++)
		to[x] = in_8_bits(from, x * step, bits, more[x & 1]);
}

/* U and V in turns, `count` of each. */
static void pair_rows(uint8_t *to, const uint8_t *u, const uint8_t *v, int count, int step, int bits, int row)
{
	const uint16_t *more = quarters[row & 1];
	int x = 0;

#ifdef __aarch64__
	for (; step == 1 && x <= count - 8; x += 8)
		vst1q_u8(to + 2 * x, vtrn2q_u8(eight(u, x, bits, more), eight(v, x, bits, more)));
#endif
	for (; x < count; x++) {
		to[2 * x] = in_8_bits(u, x * step, bits, more[x & 1]);
		to[2 * x + 1] = in_8_bits(v, x * step, bits, more[x & 1]);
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
	uint64_t now;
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

		if (bits == 8 && in->uv_step == 2 && v == u + 1)
			memcpy(uv, u, width);
		else
			pair_rows(uv, u, v, width / 2, in->uv_step, bits, row);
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
	now = host_now_ns();                   /* it can be shown from here on, not before its copy */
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
