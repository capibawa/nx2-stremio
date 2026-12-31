/* SPDX-License-Identifier: LGPL-2.1-or-later
 * trtest SEED ROUNDS: the inverse transforms of 8, 10 and 12 bits and the intra prediction of 10 bits against FFmpeg's plain C: every
 * size, mode and place of the last coefficient, with ordinary values and with the extreme ones */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libavutil/cpu.h"
#include "libavcodec/hevc/dsp.h"
#include "libavcodec/hevc/pred.h"
#define STRIDE 40                    /* more than the widest block: what is written beside one shows */
#define NEIGHBOURS (1 + 2 * 32 + 16) /* as many as the decoder has room for: the corner, two blocks and what a vector reads beyond */

static uint32_t state;
static uint32_t rnd(void) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }

/* kind 0: anything, 1: only the least and the greatest, 2: close to each other */
static int value(int kind, int least, int greatest)
{
	switch (kind) {
	case 0:  return least + (int)(rnd() % (greatest - least + 1));
	case 1:  return rnd() & 1 ? least : greatest;
	default: return (least + greatest) / 2 + (int)(rnd() % 9) - 4;
	}
}

static long tests, bad;
static void compare(const void *want, const void *got, size_t bytes, const char *what, int depth, int size, int detail)
{
	tests++;
	if (memcmp(want, got, bytes) && bad++ < 12) printf("%s of %d bits, %dx%d, %d: not what the plain C gives\n", what, depth, size, size, detail);
}

static void transforms(int depth, int kind)
{
	static int16_t in[32 * 32], a[32 * 32] __attribute__((aligned(32))), b[32 * 32] __attribute__((aligned(32)));
	HEVCDSPContext c, neon;
	av_force_cpu_flags(0);  ff_hevc_dsp_init(&c, depth);
	av_force_cpu_flags(-1); ff_hevc_dsp_init(&neon, depth);
	for (int i = 0; i < 4; i++) {
		int size = 4 << i;
		size_t bytes = size * size * sizeof(*in);
		/* The decoder gives x + y + 4 of the last coefficient. Coefficients come in groups of 4x4, from one diagonal of groups after
		 * the other: that far to the right there may be some, and in each column of groups as far down as this. */
		for (int limit = 4; limit <= 2 * size + 2; limit++) {
			for (int y = 0; y < size; y++) for (int x = 0; x < size; x++)
				in[y * size + x] = x / 4 < limit / 4 && x / 4 + y / 4 <= limit / 4 ? value(kind, -32768, 32767) : 0;
			memcpy(a, in, bytes); c.idct[i](a, limit);
			memcpy(b, in, bytes); neon.idct[i](b, limit);
			compare(a, b, bytes, "transform", depth, size, limit);
		}
		memcpy(a, in, bytes); c.idct_dc[i](a);
		memcpy(b, in, bytes); neon.idct_dc[i](b);
		compare(a, b, bytes, "transform of one coefficient", depth, size, 0);
	}
	memcpy(a, in, 32); c.transform_4x4_luma(a);
	memcpy(b, in, 32); neon.transform_4x4_luma(b);
	compare(a, b, 32, "luma transform", depth, 4, 0);
}

static void intra(int depth, int kind)
{
	static uint16_t top[NEIGHBOURS], left[NEIGHBOURS], a[(32 + 1) * STRIDE] __attribute__((aligned(64))), b[(32 + 1) * STRIDE] __attribute__((aligned(64)));
	static uint16_t left_a[NEIGHBOURS], top_a[NEIGHBOURS], left_b[NEIGHBOURS], top_b[NEIGHBOURS];
	const uint8_t *t = (uint8_t *)(top + 1), *l = (uint8_t *)(left + 1);
	HEVCPredContext c, neon;
	av_force_cpu_flags(0);  ff_hevc_pred_init(&c, depth);
	av_force_cpu_flags(-1); ff_hevc_pred_init(&neon, depth);
	for (int i = 0; i < NEIGHBOURS; i++) { top[i] = value(kind, 0, (1 << depth) - 1); left[i] = value(kind, 0, (1 << depth) - 1); }
	left[0] = top[0];
	for (int i = 0; i < 4; i++) {
		int size = 4 << i;
		for (int mode = 0; mode < 35; mode++) for (int c_idx = 0; c_idx < 2; c_idx++) {
			memset(a, 0x55, sizeof a); memset(b, 0x55, sizeof b);
			if (mode == 0) {
				c.pred_planar[i]((uint8_t *)a, t, l, STRIDE);
				neon.pred_planar[i]((uint8_t *)b, t, l, STRIDE);
			} else if (mode == 1) {
				c.pred_dc((uint8_t *)a, t, l, STRIDE, i + 2, c_idx);
				neon.pred_dc((uint8_t *)b, t, l, STRIDE, i + 2, c_idx);
			} else {
				c.pred_angular[i]((uint8_t *)a, t, l, STRIDE, c_idx, mode);
				neon.pred_angular[i]((uint8_t *)b, t, l, STRIDE, c_idx, mode);
			}
			compare(a, b, sizeof a, "intra mode", depth, size, mode);
		}
		if (i > 0) {
			memset(left_a, 0x55, sizeof left_a); memcpy(left_b, left_a, sizeof left_b);
			memcpy(top_a, left_a, sizeof top_a); memcpy(top_b, left_a, sizeof top_b);
			c.ref_filter_3tap[i - 1]((uint8_t *)(left_a + 1), (uint8_t *)(top_a + 1), l, t, size);
			neon.ref_filter_3tap[i - 1]((uint8_t *)(left_b + 1), (uint8_t *)(top_b + 1), l, t, size);
			compare(left_a, left_b, sizeof left_a, "filter on the left", depth, size, 0);
			compare(top_a, top_b, sizeof top_a, "filter on top", depth, size, 0);
		}
	}
	memcpy(left_a, left, sizeof left); memcpy(left_b, left, sizeof left);
	c.ref_filter_strong((uint8_t *)(top_a + 1), (uint8_t *)(left_a + 1), t);
	neon.ref_filter_strong((uint8_t *)(top_b + 1), (uint8_t *)(left_b + 1), t);
	compare(left_a, left_b, sizeof left_a, "strong filter on the left", depth, 32, 0);
	compare(top_a, top_b, sizeof top_a, "strong filter on top", depth, 32, 0);
}

int main(int c, char **v)
{
	int rounds = c > 2 ? atoi(v[2]) : 1;
	state = c > 1 ? atoi(v[1]) * 2654435761u | 1 : 1;
	for (int round = 0; round < rounds; round++) for (int kind = 0; kind < 3; kind++) {
		transforms(8, kind); transforms(10, kind); transforms(12, kind);
		intra(10, kind);
	}
	printf("%ld blocks compared, %ld of them wrong\n", tests, bad);
	return bad != 0;
}
