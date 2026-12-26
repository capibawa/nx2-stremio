/* SPDX-License-Identifier: LGPL-2.1-or-later
 * mctest SEED ROUNDS: the functions for 10 and 12 bits against FFmpeg's plain C: every place between pixels, size, kind and weight,
 * with ordinary pixels and with the extreme ones */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libavutil/cpu.h"
#include "libavcodec/hevc/dsp.h"
#define ROWS (64 + 16)
#define STRIDE 160
static uint16_t src[ROWS * STRIDE] __attribute__((aligned(64)));
static int16_t other[64 * 64] __attribute__((aligned(64)));
static uint16_t a[70 * STRIDE] __attribute__((aligned(64))), b[70 * STRIDE] __attribute__((aligned(64)));
static int16_t ta[64 * 64] __attribute__((aligned(64))), tb[64 * 64] __attribute__((aligned(64)));
static uint32_t state = 1;
static uint32_t rnd(void) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
static long tests, bad, beyond;
static void wrong(const char *what, int w, int h, int mx, int my, int x, int y, int want, int got)
{
	if (bad++ < 12) printf("%s %dx%d at %d,%d: pixel %d,%d is %d, not %d\n", what, w, h, mx, my, x, y, got, want);
}
int main(int c, char **v)
{
	static const int widths[10] = { 2, 4, 6, 8, 12, 16, 24, 32, 48, 64 }, heights[] = { 2, 4, 7, 8, 16, 64 };
	int rounds = c > 2 ? atoi(v[2]) : 1;
	static const char *kinds[5] = { "put", "uni", "uni_w", "bi", "bi_w" };
	state = c > 1 ? atoi(v[1]) * 2654435761u | 1 : 1;
	for (int depth = 10; depth <= 12; depth += 2) {
	HEVCDSPContext ref, neon;
	const int white = (1 << depth) - 1;
	av_force_cpu_flags(0); ff_hevc_dsp_init(&ref, depth);
	av_force_cpu_flags(-1); ff_hevc_dsp_init(&neon, depth);
	if (ref.put_hevc_qpel[5][1][1] == neon.put_hevc_qpel[5][1][1]) { printf("the same functions twice\n"); return 1; }
	for (int round = 0; round < rounds; round++)
	for (int kindof = 0; kindof < 3; kindof++) {          /* pixels: any, black or white, a pattern that is worst for a filter */
		for (int i = 0; i < ROWS * STRIDE; i++) {
			static const int8_t f[8] = { -1, 4, -11, 40, 40, -11, 4, -1 };
			int x = i % STRIDE, y = i / STRIDE;
			src[i] = kindof == 0 ? rnd() & white : kindof == 1 ? (rnd() & 1) * white :
				 ((f[(x + round) & 7] > 0) == (f[(y + round / 3) & 7] > 0)) != (round & 1) ? white : 0;
		}
		/* what the first of two pictures may have left there */
		for (int i = 0; i < 64 * 64; i++) other[i] = kindof == 1 ? (rnd() & 1 ? 22506 : -6138) : (int)(rnd() % 28645) - 6138;
		for (int luma = 1; luma >= 0; luma--) for (int i = 0; i < 10; i++) for (int hh = 0; hh < 6; hh++)
		for (int mx = 0; mx < (luma ? 4 : 8); mx++) for (int my = 0; my < (luma ? 4 : 8); my++)
		for (int k = 0; k < 5; k++) {
			int w = widths[i], h = heights[hh], denom = rnd() % 8, w0 = (int)(rnd() % 256) - 128 + (1 << denom), w1 = (int)(rnd() % 256) - 128 + (1 << denom);
			int ox = (int)(rnd() % 256) - 128, ds = (w + 6) * 2;   /* rows close to each other: what is written beside them shows */
			const uint8_t *s = (const uint8_t *)(src + 6 * STRIDE + 8 + (rnd() & 7));
			char name[32];
#define T(ctx, m) (luma ? ctx.put_hevc_qpel##m[i][!!my][!!mx] : ctx.put_hevc_epel##m[i][!!my][!!mx])
			for (int q = 0; q < 70 * STRIDE; q++) a[q] = b[q] = 0x5555;
			memset(ta, 0x55, sizeof ta); memset(tb, 0x55, sizeof tb);
			snprintf(name, sizeof name, "%s %s", luma ? "luma" : "chroma", kinds[k]);
			tests++;
			switch (k) {
			case 0: T(ref, )(ta, s, STRIDE * 2, h, mx, my, w); T(neon, )(tb, s, STRIDE * 2, h, mx, my, w); break;
			case 1: T(ref, _uni)((uint8_t *)a, ds, s, STRIDE * 2, h, mx, my, w); T(neon, _uni)((uint8_t *)b, ds, s, STRIDE * 2, h, mx, my, w); break;
			case 2: T(ref, _uni_w)((uint8_t *)a, ds, s, STRIDE * 2, h, denom, w1, ox, mx, my, w); T(neon, _uni_w)((uint8_t *)b, ds, s, STRIDE * 2, h, denom, w1, ox, mx, my, w); break;
			case 3: T(ref, _bi)((uint8_t *)a, ds, s, STRIDE * 2, other, h, mx, my, w); T(neon, _bi)((uint8_t *)b, ds, s, STRIDE * 2, other, h, mx, my, w); break;
			case 4: T(ref, _bi_w)((uint8_t *)a, ds, s, STRIDE * 2, other, h, denom, w0, w1, 2 * ox, mx, my, w); T(neon, _bi_w)((uint8_t *)b, ds, s, STRIDE * 2, other, h, denom, w0, w1, 2 * ox, mx, my, w); break;
			}
			if (!k) {
				for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
					if (ta[y * 64 + x] != tb[y * 64 + x]) {
						/* where the plain C runs over its 16 bits */
						if (tb[y * 64 + x] == 32767 && ta[y * 64 + x] < -32000) beyond++;
						else wrong(name, w, h, mx, my, x, y, ta[y * 64 + x], tb[y * 64 + x]);
					}
			} else for (int q = 0; q < ds / 2 * (h + 1); q++)
				if (a[q] != b[q]) wrong(name, w, h, mx, my, q % (ds / 2), q / (ds / 2), a[q], b[q]);
		}
		for (int left = 0; left < 32; left++) for (int i = 0; i < 5; i++) {
			static const int sw[5] = { 8, 16, 32, 48, 64 };
			int16_t off[5] = { 0 };
			int w = sw[i] - (rnd() & 1) * 4, h = 1 + rnd() % 64, ds = (w + 6) * 2;
			for (int q = 1; q < 5; q++) off[q] = ((int)(rnd() % 63) - 31) * (kindof ? 1 : 4 << (depth - 10));
			for (int q = 0; q < 70 * STRIDE; q++) a[q] = b[q] = 0x5555;
			tests++;
			ref.sao_band_filter[i]((uint8_t *)a, (uint8_t *)(src + 9), ds, STRIDE * 2, off, left, w, h);
			neon.sao_band_filter[i]((uint8_t *)b, (uint8_t *)(src + 9), ds, STRIDE * 2, off, left, w, h);
			for (int q = 0; q < ds / 2 * (h + 1); q++)
				if (a[q] != b[q]) wrong("band", w, h, left, 0, q % (ds / 2), q / (ds / 2), a[q], b[q]);
		}
	}
	}
	printf("%ld blocks compared, %ld values wrong, %ld beyond 16 bits in the plain C\n", tests, bad, beyond);
	return bad != 0;
}
