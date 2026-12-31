/*
 * bits - picture.c's way from 9 to 12 bits, and from planes of any size, to
 * what the screen is given: every number against the plain calculation, and
 * four neighbours of one value against that value. test/decoder/run.sh runs it
 * for the console's processor, too.
 */
#include <stdio.h>
#include <time.h>
#include "picture.c"

struct host_lock *host_lock_new(void) { return (struct host_lock *)1; }
void host_lock_acquire(struct host_lock *l) { (void)l; }
void host_lock_release(struct host_lock *l) { (void)l; }
uint8_t *picture_room(struct room **room, size_t size) { return (uint8_t *)(*room = realloc(*room, size)); }
void host_log(const char *fmt, ...) { (void)fmt; }
uint64_t host_now_ns(void) { static uint64_t now; return now += 40000000; }

static int expected(int value, int bits, int x, int row)
{
	static const int quarters[2][2] = { { 0, 2 }, { 3, 1 } };
	int unit = 1 << (bits - 8), out = bits == 8 ? value : (value + quarters[row & 1][x & 1] * unit / 4) / unit;

	return out > 255 ? 255 : out;
}

/* across, down: how much smaller U and V are; pairs: they take turns. */
static int check(int width, int height, int bits, int across, int down, int pairs)
{
	int size = bits > 8 ? 2 : 1, uw = (width + across) >> across, uh = (height + down) >> down, wrong = 0;
	int ys = width * size + 32, us = uw * size * (pairs ? 2 : 1) + 32;
	uint8_t *y = malloc(ys * height + 16), *u = malloc(us * uh + 16), *v = malloc(us * uh + 16);
	struct gx_picture in = {
		.y = y, .u = u, .v = pairs ? u + size : v, .y_stride = ys, .uv_stride = us << (1 - down), .uv_step = (pairs ? 2 : 1) << (1 - across),
		.width = width, .height = height,
	};
	const struct picture *out;

#define AT(plane, i) (bits > 8 ? ((uint16_t *)(plane))[i] : (plane)[i])
	for (int row = 0; row < height; row++)
		for (int x = 0; x < ys / size; x++)
			if (bits > 8) ((uint16_t *)(y + row * ys))[x] = rand() % 7 ? rand() & ((1 << bits) - 1) : (1 << bits) - 1; else y[row * ys + x] = rand();
	for (int row = 0; row < uh; row++)
		for (int x = 0; x < us / size; x++)
			if (bits > 8) { ((uint16_t *)(u + row * us))[x] = rand() & ((1 << bits) - 1); ((uint16_t *)(v + row * us))[x] = rand() & ((1 << bits) - 1); }
			else { u[row * us + x] = rand(); v[row * us + x] = rand(); }
	gx_picture_place(0, 0, 100, 100);
	if (picture_show(&in, bits, NULL, 0))
		return printf("refused\n");
	pictures[1].due = 0;
	out = picture_take();
	for (int row = 0; row < out->height; row++)
		for (int x = 0; x < out->width; x++)
			wrong += out->y[row * out->width + x] != expected(AT(y + row * ys, x), bits, x, row);
	for (int row = 0; row < out->height / 2; row++)
		for (int x = 0; x < out->width / 2; x++) {
			const uint8_t *uv = out->y + out->width * out->height + row * out->width + 2 * x;

			wrong += uv[0] != expected(AT(in.u + row * in.uv_stride, x * in.uv_step), bits, x, row);
			wrong += uv[1] != expected(AT(in.v + row * in.uv_stride, x * in.uv_step), bits, x, row);
		}
	free(y); free(u); free(v);
	printf("%dx%d, %d bits, colours %s, %s: %d wrong\n", width, height, bits, !across ? "whole" : !down ? "half" : "a quarter", pairs ? "in turns" : "apart", wrong);
	return wrong;
}

/* A row of any width, whose numbers are `step` apart, and nothing written beside it. */
static int check_row(int width, int step, int bits, int row)
{
	uint16_t numbers[200];
	uint8_t *from = (uint8_t *)numbers, to[101];
	int wrong;

	for (int x = 0; x < 200; x++)
		numbers[x] = bits == 8 ? rand() : rand() % 7 ? rand() & ((1 << bits) - 1) : (1 << bits) - 1;
	to[width] = 7;
	picture_row(to, from, width, step, bits, row);
	wrong = to[width] != 7;
	for (int x = 0; x < width; x++)
		wrong += to[x] != expected(AT(from, x * step), bits, x, row);
	return wrong;
}

int main(void)
{
	int wrong = 0, lost = 0;

	for (int bits = 8; bits <= 12; bits++) {
		for (int i = 0; i < 101 * 4; i++)
			wrong += check_row(i / 4, 1 + i % 2, bits, i >> 1 & 1);
		wrong += check(64, 36, bits, 1, 1, 0) + check(1922, 806, bits, 1, 1, 0) + check(102, 50, bits, 1, 0, 0) + check(98, 34, bits, 0, 0, 0) + check(70, 22, bits, 1, 1, 1);
		if (bits == 8)
			continue;
		for (int value = 0; value < (255 << (bits - 8)); value++) {   /* four neighbours have the value back */
			int sum = 0;

			for (int i = 0; i < 4; i++)
				sum += expected(value, bits, i & 1, i >> 1);
			lost += sum != value * 4 >> (bits - 8);
		}
	}
	printf("%d values not kept by four neighbours\n", lost);
	return printf("%s\n", wrong || lost ? "FAIL" : "PASS") != 5 || wrong || lost;
}
