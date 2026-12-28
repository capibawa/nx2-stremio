/*
 * rgb10 - what the Switch 2's decoder makes of films with 10 bits.
 *
 * It gives them only as red, green and blue: 10 bits each, red lowest, and 2
 * more. For that it takes every film for one of BT.2020 in the full range
 * (video_nx2.c), whose sums are undone here: Y, U and V are the film's own then,
 * whatever its colours are. U and V had been made for each dot: in each first
 * row of two, a quarter of what a dot has is from its neighbour's, on the left
 * for one dot and on the right for the next. So both together have them where
 * they were; each second row is halfway to the ones below.
 *
 * The image is in tiles of 16 dots and 128 rows, which are 8 KB: 8 rows after 8
 * rows, and those in four parts, of 8 dots and 4 rows each, that begin with
 * the first 4 dots of the rows.
 *
 * With 8 bits, as all pictures here: see picture_row() for the rest. A film of
 * 4K has 200 million dots a second.
 */
#include "rgb10.h"

/* BT.2020's red, green and blue in Y, of 65536, and 32768 / 1.8814 and / 1.4746
 * for U and V. */
enum { RED = 17216, GREEN = 44434, BLUE = 3886, TO_U = 17417, TO_V = 22222 };

/* Of 8 dots in two rows, Y for each and U and V for each other one. The colours
 * have 16 bits here. */
#ifdef __aarch64__
#include <arm_neon.h>

struct colours {
	uint16x8_t red, blue, y;
};

static inline struct colours colours_of(uint32x4_t first, uint32x4_t others)
{
	uint16x8_t low = vuzp1q_u16(vreinterpretq_u16_u32(first), vreinterpretq_u16_u32(others));
	uint16x8_t high = vuzp2q_u16(vreinterpretq_u16_u32(first), vreinterpretq_u16_u32(others));
	uint16x8_t ten = vdupq_n_u16(0xffc0);
	uint16x8_t red = vshlq_n_u16(low, 6), blue = vandq_u16(vshlq_n_u16(high, 2), ten);
	uint16x8_t green = vandq_u16(vsriq_n_u16(vshlq_n_u16(high, 12), low, 4), ten);
	uint32x4_t y = vmull_n_u16(vget_low_u16(red), RED), z = vmull_high_n_u16(red, RED);

	y = vmlal_n_u16(vmlal_n_u16(y, vget_low_u16(green), GREEN), vget_low_u16(blue), BLUE);
	z = vmlal_high_n_u16(vmlal_high_n_u16(z, green, GREEN), blue, BLUE);
	return (struct colours){ red, blue, vuzp2q_u16(vreinterpretq_u16_u32(y), vreinterpretq_u16_u32(z)) };
}

static inline void eight_dots(const uint32_t *in, uint8_t *y, uint8_t *next, uint8_t *uv, int odd)
{
	static const uint16_t more[2][8] = {
		{ 32, 160, 32, 160, 32, 160, 32, 160 }, { 224, 96, 224, 96, 224, 96, 224, 96 },
	}, more_colour[2][8] = {
		{ 16400, 16400, 16464, 16464, 16400, 16400, 16464, 16464 }, { 16496, 16496, 16432, 16432, 16496, 16496, 16432, 16432 },
	};
	static const int16_t to[8] = { TO_U, TO_U, TO_U, TO_U, TO_V, TO_V, TO_V, TO_V };
	struct colours a = colours_of(vld1q_u32(in), vld1q_u32(in + 16)), b = colours_of(vld1q_u32(in + 4), vld1q_u32(in + 20));
	uint16x8_t both = vhaddq_u16(vuzp1q_u16(a.blue, a.red), vuzp2q_u16(a.blue, a.red));
	uint16x8_t grey = vhaddq_u16(vuzp1q_u16(a.y, a.y), vuzp2q_u16(a.y, a.y));
	int16x8_t u_v = vqrdmulhq_s16(vreinterpretq_s16_u16(vhsubq_u16(both, grey)), vld1q_s16(to));

	vst1_u8(y, vshrn_n_u16(vqaddq_u16(a.y, vld1q_u16(more[0])), 8));
	vst1_u8(next, vshrn_n_u16(vqaddq_u16(b.y, vld1q_u16(more[1])), 8));
	vst1_u8(uv, vqshrn_n_u16(vaddq_u16(vreinterpretq_u16_s16(vzip1q_s16(u_v, vextq_s16(u_v, u_v, 4))), vld1q_u16(more_colour[odd])), 7));
}
#else
static uint32_t y_of(uint32_t dot)
{
	return (((dot & 1023) << 6) * RED + ((dot >> 10 & 1023) << 6) * GREEN + ((dot >> 20 & 1023) << 6) * BLUE) >> 16;
}

static uint8_t in_8_bits(int v)
{
	return v > 255 ? 255 : v;
}

/* U or V: how much more blue or red there is than grey. */
static uint8_t colour(uint32_t both, int grey, int part, int more)
{
	int over = ((int)(both >> 1) - grey) >> 1;

	return in_8_bits((16384 + more + ((over * part * 2 + 32768) >> 16)) >> 7);
}

static void eight_dots(const uint32_t *in, uint8_t *y, uint8_t *next, uint8_t *uv, int odd)
{
	uint32_t red = 0, blue = 0, grey = 0;

	for (int x = 0; x < 8; x++) {
		const uint32_t *dot = in + (x & 4) * 4 + (x & 3);
		uint32_t a = y_of(dot[0]);
		int more = odd ? (x & 2 ? 48 : 112) : (x & 2 ? 80 : 16);

		y[x] = in_8_bits((a + (x & 1 ? 160 : 32)) >> 8);
		next[x] = in_8_bits((y_of(dot[4]) + (x & 1 ? 96 : 224)) >> 8);
		red += (dot[0] & 1023) << 6;
		blue += (dot[0] >> 20 & 1023) << 6;
		grey += a;
		if (!(x & 1))
			continue;
		uv[x - 1] = colour(blue, grey >> 1, TO_U, more);
		uv[x] = colour(red, grey >> 1, TO_V, more);
		red = blue = grey = 0;
	}
}
#endif

void rgb10_planes(const uint8_t *image, int across, int width, int height, uint8_t *y, uint8_t *uv, size_t row)
{
	for (int top = 0; top < height; top += 128) {
		for (int left = 0; left < width; left += 16) {
			const uint8_t *tile = image + ((size_t)top / 128 * across + left / 16) * 8192;

			for (int i = 0; i < 128 && top + i < height; i += 2) {
				const uint32_t *in = (const uint32_t *)(tile + i / 8 * 512 + (i & 4) * 32 + (i & 2) * 16);
				uint8_t *to = y + (top + i) * row + left, *colours = uv + (top + i) / 2 * row + left;

				eight_dots(in, to, to + row, colours, i >> 1 & 1);
				eight_dots(in + 64, to + 8, to + row + 8, colours + 8, i >> 1 & 1);
			}
		}
	}
}
