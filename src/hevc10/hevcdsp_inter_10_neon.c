/* SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * HEVC motion compensation and band offset for pictures of 10 and 12 bits, with NEON.
 *
 * FFmpeg has these for 8 bits only. What they give is the same as what the
 * plain C of dsp_template.c gives (tests/checkasm: hevc_pel, hevc_sao).
 *
 * The first filter of a block is applied to pixels, and its result is wanted
 * without its last two bits. With pixels of 10 bits the sum itself needs 17
 * bits. So it is taken apart into four times a high part and a low part that
 * each fit into 16: eight pixels at a time instead of four, with sums instead
 * of most of the products. With 12 bits that is not enough: 32 bits it is.
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include <arm_neon.h>
#include <string.h>

#include "libavutil/attributes.h"
#include "libavutil/common.h"
#include "libavutil/macros.h"
#include "libavcodec/hevc/dsp.h"

void ff_hevc_inter_init_high_neon(HEVCDSPContext *c, int bit_depth);

/* Between the two filters of a block values are kept less this, so that the
 * sum of two of them fits into 16 bits as well. What the second filter gives
 * is still less it: with some checkered patterns the whole would not fit. */
#define BIAS 8192

/* What becomes of a filtered value of 14 bits. */
enum kind {
    PUT,        /* kept, for the other direction or the other picture */
    UNI,        /* a pixel */
    BI,         /* a pixel, together with the value of the other picture */
    UNI_W,      /* the same two with weights */
    BI_W,
};

struct weights {
    int16_t w0, w1;         /* of the other picture's value and of this one's */
    int32x4_t shift, offset;
};

static av_always_inline struct weights weigh(int shift, int offset, int wx0, int wx1)
{
    return (struct weights){ wx0, wx1, vdupq_n_s32(-shift), vdupq_n_s32(offset) };
}

static av_always_inline int16x8_t clip(int16x8_t v, const int depth)
{
    return vminq_s16(vmaxq_s16(v, vdupq_n_s16(0)), vdupq_n_s16((1 << depth) - 1));
}

static av_always_inline void store(int16_t *dst, int16x8_t v, int n)
{
    if (n == 8)
        vst1q_s16(dst, v);
    else {
        if (n & 4) {
            vst1_s16(dst, vget_low_s16(v));
            v    = vextq_s16(v, v, 4);
            dst += 4;
        }
        if (n & 2)
            vst1_lane_s32((int32_t *)dst, vreinterpret_s32_s16(vget_low_s16(v)), 0);
    }
}

/* v: eight values, less `less`; n: how many of them are wanted. */
static av_always_inline void finish(int16_t *dst, int16x8_t v, const int less, const int16_t *other,
                                    const enum kind kind, const struct weights *w, int n, const int depth)
{
    if (kind == PUT) {
        /* There is room for all of them. */
        vst1q_s16(dst, less ? vqaddq_s16(v, vdupq_n_s16(less)) : v);
        return;
    }
    if (kind == UNI || kind == BI) {
        int shift = 14 - depth;

        if (kind == BI) {
            /* Halving loses nothing that counts. */
            v = vhaddq_s16(v, vld1q_s16(other));
            shift++;
        }
        v = depth == 12 ? vrshrq_n_s16(v, 2) : vrshrq_n_s16(v, 4);
        if (less)
            v = vaddq_s16(v, vdupq_n_s16(less >> shift));
        v = clip(v, depth);
    } else {
        const int32x4_t rest = vdupq_n_s32(less * w->w1);
        int32x4_t lo = less ? vmlal_n_s16(rest, vget_low_s16(v), w->w1) : vmull_n_s16(vget_low_s16(v), w->w1);
        int32x4_t hi = less ? vmlal_n_s16(rest, vget_high_s16(v), w->w1) : vmull_n_s16(vget_high_s16(v), w->w1);

        if (kind == UNI_W) {
            lo = vaddq_s32(vrshlq_s32(lo, w->shift), w->offset);
            hi = vaddq_s32(vrshlq_s32(hi, w->shift), w->offset);
        } else {
            int16x8_t o = vld1q_s16(other);

            lo = vmlal_n_s16(lo, vget_low_s16(o), w->w0);
            hi = vmlal_n_s16(hi, vget_high_s16(o), w->w0);
            lo = vshlq_s32(vaddq_s32(lo, w->offset), w->shift);
            hi = vshlq_s32(vaddq_s32(hi, w->offset), w->shift);
        }
        v = vreinterpretq_s16_u16(vminq_u16(vcombine_u16(vqmovun_s32(lo), vqmovun_s32(hi)),
                                            vdupq_n_u16((1 << depth) - 1)));
    }
    store(dst, v, n);
}

/* The filters. `m` is the place between two pixels in quarters (luma) or
 * eighths (chroma); beyond the half it is the same filter from the other end. */

/* For the second filter `shift` is 6; what is at p[0], p[step], ... p[7 * step]
 * are values of the first one, less BIAS. */
static av_always_inline int16x8_t luma_sums(const int16_t *p, ptrdiff_t step, const int m, const int shift)
{
#define P(i) vld1q_s16(p + (m == 3 ? 7 - (i) : (i)) * step)
    int32x4_t lo, hi;

    if (m == 2) {
        int16x8_t p07 = vaddq_s16(P(0), P(7));
        int16x8_t p16 = vaddq_s16(P(1), P(6));
        int16x8_t p25 = vaddq_s16(P(2), P(5));
        int16x8_t p34 = vaddq_s16(P(3), P(4));

        lo = vmull_n_s16(vget_low_s16(p34), 40);
        hi = vmull_n_s16(vget_high_s16(p34), 40);
        lo = vmlsl_n_s16(lo, vget_low_s16(p25), 11);
        hi = vmlsl_n_s16(hi, vget_high_s16(p25), 11);
        lo = vmlal_n_s16(lo, vget_low_s16(p16), 4);
        hi = vmlal_n_s16(hi, vget_high_s16(p16), 4);
        lo = vsubw_s16(lo, vget_low_s16(p07));
        hi = vsubw_s16(hi, vget_high_s16(p07));
    } else {
        int16x8_t p60 = vsubq_s16(P(6), P(0));
        int16x8_t p1 = P(1), p2 = P(2), p3 = P(3), p4 = P(4), p5 = P(5);

        lo = vmull_n_s16(vget_low_s16(p3), 58);
        hi = vmull_n_s16(vget_high_s16(p3), 58);
        lo = vmlal_n_s16(lo, vget_low_s16(p4), 17);
        hi = vmlal_n_s16(hi, vget_high_s16(p4), 17);
        lo = vmlsl_n_s16(lo, vget_low_s16(p2), 10);
        hi = vmlsl_n_s16(hi, vget_high_s16(p2), 10);
        lo = vmlsl_n_s16(lo, vget_low_s16(p5), 5);
        hi = vmlsl_n_s16(hi, vget_high_s16(p5), 5);
        lo = vmlal_n_s16(lo, vget_low_s16(p1), 4);
        hi = vmlal_n_s16(hi, vget_high_s16(p1), 4);
        lo = vaddw_s16(lo, vget_low_s16(p60));
        hi = vaddw_s16(hi, vget_high_s16(p60));
    }
    return shift == 4 ? vcombine_s16(vshrn_n_s32(lo, 4), vshrn_n_s32(hi, 4))
                      : vcombine_s16(vshrn_n_s32(lo, 6), vshrn_n_s32(hi, 6));
#undef P
}

/* Pixels at p[0], p[step], ... p[7 * step]. */
static av_always_inline int16x8_t luma_pixels(const int16_t *p, ptrdiff_t step, const int m, const int depth)
{
#define P(i) vld1q_s16(p + (m == 3 ? 7 - (i) : (i)) * step)
    if (depth == 12)
        return luma_sums(p, step, m, 4);
    if (m == 2) {               /* -1 4 -11 40 40 -11 4 -1 */
        int16x8_t p07 = vaddq_s16(P(0), P(7));
        int16x8_t p16 = vaddq_s16(P(1), P(6));
        int16x8_t p25 = vaddq_s16(P(2), P(5));
        int16x8_t p34 = vaddq_s16(P(3), P(4));
        int16x8_t high = vmlsq_n_s16(vmlaq_n_s16(p16, p34, 10), p25, 3);

        return vsraq_n_s16(high, vsubq_s16(p25, p07), 2);
    } else {                    /* -1 4 -10 58 17 -5 1 0 */
        int16x8_t p3 = P(3), p4 = P(4);
        int16x8_t both = vsubq_s16(p3, P(2));
        int16x8_t high, low;

        both = vaddq_s16(vaddq_s16(both, both), vsubq_s16(p4, P(5)));
        high = vmlaq_n_s16(vmlaq_n_s16(vaddq_s16(both, P(1)), p3, 12), p4, 3);
        low  = vaddq_s16(both, vsubq_s16(P(6), P(0)));
        return vsraq_n_s16(high, low, 2);
    }
#undef P
}

/* Half of each coefficient (all are even), the outer two without their sign. */
static const uint16_t chroma_half[8][4] = {
    { 0 }, { 1, 29, 5, 1 }, { 2, 27, 8, 1 }, { 3, 23, 14, 2 }, { 2, 18, 18, 2 },
    { 2, 14, 23, 3 }, { 1, 8, 27, 2 }, { 1, 5, 29, 1 },
};

static av_always_inline int16x8_t chroma_sums(const int16_t *p, ptrdiff_t step, uint16x4_t half, const int shift)
{
#define P(i) vld1q_s16(p + (i) * step)
    int16x4_t c = vreinterpret_s16_u16(half);
    int16x8_t p0 = P(0), p1 = P(1), p2 = P(2), p3 = P(3);
    int32x4_t lo = vmull_lane_s16(vget_low_s16(p1), c, 1);
    int32x4_t hi = vmull_lane_s16(vget_high_s16(p1), c, 1);

    lo = vmlal_lane_s16(lo, vget_low_s16(p2), c, 2);
    hi = vmlal_lane_s16(hi, vget_high_s16(p2), c, 2);
    lo = vmlsl_lane_s16(lo, vget_low_s16(p0), c, 0);
    hi = vmlsl_lane_s16(hi, vget_high_s16(p0), c, 0);
    lo = vmlsl_lane_s16(lo, vget_low_s16(p3), c, 3);
    hi = vmlsl_lane_s16(hi, vget_high_s16(p3), c, 3);
    return shift == 4 ? vcombine_s16(vshrn_n_s32(lo, 3), vshrn_n_s32(hi, 3))
                      : vcombine_s16(vshrn_n_s32(lo, 5), vshrn_n_s32(hi, 5));
#undef P
}

/* Half the sum fits into 16 bits once it cannot be negative. */
static av_always_inline int16x8_t chroma_pixels(const int16_t *p, ptrdiff_t step, uint16x4_t c, const int depth)
{
#define P(i) vld1q_u16((const uint16_t *)p + (i) * step)
    uint16x8_t sum = vdupq_n_u16(BIAS);

    if (depth == 12)
        return chroma_sums(p, step, c, 4);
    sum = vmlaq_lane_u16(sum, P(1), c, 1);
    sum = vmlaq_lane_u16(sum, P(2), c, 2);
    sum = vmlsq_lane_u16(sum, P(0), c, 0);
    sum = vmlsq_lane_u16(sum, P(3), c, 3);
    return vsubq_s16(vreinterpretq_s16_u16(vshrq_n_u16(sum, 1)), vdupq_n_s16(BIAS / 2));
#undef P
}

/* All of the block, eight at a time; the last of a row may be fewer. */
#define BLOCK(src_step, less, filtered)                                             \
    do {                                                                        \
        for (int y = 0; y < height; y++) {                                      \
            int x = 0;                                                          \
            for (; x + 8 <= width; x += 8)                                      \
                finish(dst + x, filtered, less, other + x, kind, &w, 8, depth);        \
            if (x < width)                                                      \
                finish(dst + x, filtered, less, other + x, kind, &w, width - x, depth);\
            src   += (src_step);                                                \
            dst   += dst_stride;                                                \
            other += MAX_PB_SIZE;                                               \
        }                                                                       \
    } while (0)

/* `statement` for the place M, known when it is compiled. */
#define FOR_PLACE(place, statement)                                             \
    do {                                                                        \
        if ((place) == 1)      { enum { M = 1 }; statement; }                   \
        else if ((place) == 2) { enum { M = 2 }; statement; }                   \
        else                   { enum { M = 3 }; statement; }                   \
    } while (0)

/* The first filter, for the second to go on with. */
#define FIRST(rows, filtered)                                                   \
    do {                                                                        \
        for (int y = 0; y < (rows); y++, src += src_stride, tmp += MAX_PB_SIZE) \
            for (int x = 0; x < width; x += 8)                                  \
                vst1q_s16(tmp + x, vsubq_s16(filtered, vdupq_n_s16(BIAS)));     \
    } while (0)

static av_always_inline void luma_first(int16_t *tmp, const int16_t *src, ptrdiff_t src_stride,
                                        int width, int height, int mx, const int depth)
{
    FOR_PLACE(mx, FIRST(height, luma_pixels(src + x, 1, M, depth)));
}

static av_always_inline void chroma_first(int16_t *tmp, const int16_t *src, ptrdiff_t src_stride,
                                          int width, int height, int mx, const int depth)
{
    const uint16x4_t c = vld1_u16(chroma_half[mx]);

    FIRST(height, chroma_pixels(src + x, 1, c, depth));
}

/* Strides are in pixels here. mx or my is 0 where a block is filtered in one
 * direction only, both are where it is just copied. */
static av_always_inline void luma(int16_t *dst, ptrdiff_t dst_stride, const int16_t *src, ptrdiff_t src_stride,
                                  const int16_t *other, int width, int height, int mx, int my,
                                  const enum kind kind, const struct weights w, const int depth)
{
    int16_t tmp[(MAX_PB_SIZE + 7) * MAX_PB_SIZE];

    if (mx && my) {
        luma_first(tmp, src - 3 * src_stride - 3, src_stride, width, height + 7, mx, depth);
        src = tmp;
        FOR_PLACE(my, BLOCK(MAX_PB_SIZE, BIAS, luma_sums(src + x, MAX_PB_SIZE, M, 6)));
    } else if (mx) {
        src -= 3;
        FOR_PLACE(mx, BLOCK(src_stride, 0, luma_pixels(src + x, 1, M, depth)));
    } else {
        src -= 3 * src_stride;
        FOR_PLACE(my, BLOCK(src_stride, 0, luma_pixels(src + x, src_stride, M, depth)));
    }
}

static av_always_inline void chroma(int16_t *dst, ptrdiff_t dst_stride, const int16_t *src, ptrdiff_t src_stride,
                                    const int16_t *other, int width, int height, int mx, int my,
                                    const enum kind kind, const struct weights w, const int depth)
{
    int16_t tmp[(MAX_PB_SIZE + 3) * MAX_PB_SIZE];
    const uint16x4_t c = vld1_u16(chroma_half[my ? my : mx]);

    if (mx && my) {
        chroma_first(tmp, src - src_stride - 1, src_stride, width, height + 3, mx, depth);
        src = tmp;
        BLOCK(MAX_PB_SIZE, BIAS, chroma_sums(src + x, MAX_PB_SIZE, c, 6));
    } else if (mx) {
        src -= 1;
        BLOCK(src_stride, 0, chroma_pixels(src + x, 1, c, depth));
    } else {
        src -= src_stride;
        BLOCK(src_stride, 0, chroma_pixels(src + x, src_stride, c, depth));
    }
}

static av_always_inline void whole(int16_t *dst, ptrdiff_t dst_stride, const int16_t *src, ptrdiff_t src_stride,
                                   const int16_t *other, int width, int height, int mx, int my,
                                   const enum kind kind, const struct weights w, const int depth)
{
    BLOCK(src_stride, 0, depth == 12 ? vshlq_n_s16(vld1q_s16(src + x), 2) : vshlq_n_s16(vld1q_s16(src + x), 4));
}

#define FUNCTIONS(block, depth)                                                                                        \
FUNCTIONS_BUT_UNI(block, depth)                                                                                        \
static void block ## _uni_ ## depth(uint8_t *dst, ptrdiff_t dst_stride, const uint8_t *src, ptrdiff_t src_stride,         \
                          int height, intptr_t mx, intptr_t my, int width)                                      \
{                                                                                                               \
    block((int16_t *)dst, dst_stride / 2, (const int16_t *)src, src_stride / 2, (int16_t *)dst, width, height,  \
          mx, my, UNI, (struct weights){ 0 }, depth);                                                                  \
}

#define FUNCTIONS_BUT_UNI(block, depth)                                                                                \
static void block ## _put_ ## depth(int16_t *dst, const uint8_t *src, ptrdiff_t src_stride,                               \
                          int height, intptr_t mx, intptr_t my, int width)                                      \
{                                                                                                               \
    block(dst, MAX_PB_SIZE, (const int16_t *)src, src_stride / 2, dst, width, height, mx, my, PUT,              \
          (struct weights){ 0 }, depth);                                                                               \
}                                                                                                               \
static void block ## _bi_ ## depth(uint8_t *dst, ptrdiff_t dst_stride, const uint8_t *src, ptrdiff_t src_stride,          \
                         const int16_t *other, int height, intptr_t mx, intptr_t my, int width)                 \
{                                                                                                               \
    block((int16_t *)dst, dst_stride / 2, (const int16_t *)src, src_stride / 2, other, width, height,           \
          mx, my, BI, (struct weights){ 0 }, depth);                                                                   \
}                                                                                                               \
static void block ## _uni_w_ ## depth(uint8_t *dst, ptrdiff_t dst_stride, const uint8_t *src, ptrdiff_t src_stride,       \
                            int height, int denom, int wx, int ox, intptr_t mx, intptr_t my, int width)         \
{                                                                                                               \
    block((int16_t *)dst, dst_stride / 2, (const int16_t *)src, src_stride / 2, (int16_t *)dst, width, height,  \
          mx, my, UNI_W, weigh(denom + 14 - depth, ox * (1 << (depth - 8)), 0, wx), depth);                                                       \
}                                                                                                               \
static void block ## _bi_w_ ## depth(uint8_t *dst, ptrdiff_t dst_stride, const uint8_t *src, ptrdiff_t src_stride,        \
                           const int16_t *other, int height, int denom, int wx0, int wx1, int ox,               \
                           intptr_t mx, intptr_t my, int width)                                                 \
{                                                                                                               \
    block((int16_t *)dst, dst_stride / 2, (const int16_t *)src, src_stride / 2, other, width, height,           \
          mx, my, BI_W, weigh(denom + 15 - depth, (ox * (1 << (depth - 8)) + 1) * (1 << (denom + 14 - depth)), wx0, wx1), depth);                                                      \
}

FUNCTIONS(luma, 10)
FUNCTIONS(chroma, 10)
FUNCTIONS_BUT_UNI(whole, 10)
FUNCTIONS(luma, 12)
FUNCTIONS(chroma, 12)
FUNCTIONS_BUT_UNI(whole, 12)

/* A block as it is. */
static void copy(uint8_t *_dst, ptrdiff_t dst_stride, const uint8_t *_src, ptrdiff_t src_stride,
                 int height, intptr_t mx, intptr_t my, int width)
{
    for (int y = 0; y < height; y++, _dst += dst_stride, _src += src_stride) {
        int16_t *dst = (int16_t *)_dst;
        const int16_t *src = (const int16_t *)_src;

        for (int x = 0; x < width; x += 8)
            store(dst + x, vld1q_s16(src + x), FFMIN(width - x, 8));
    }
}

static av_always_inline void sao_band(uint8_t *_dst, const uint8_t *_src, ptrdiff_t dst_stride, ptrdiff_t src_stride,
                                      const int16_t *offsets, int left_class, int width, int height, const int depth)
{
    int16_t *dst = (int16_t *)_dst;
    const int16_t *src = (const int16_t *)_src;
    /* Four of the 32 bands have an offset. A band's number, counted from the
     * first of them, picks two bytes; beyond the table that gives 0. */
    const uint8x16_t table = vcombine_u8(vreinterpret_u8_s16(vld1_s16(offsets + 1)), vdup_n_u8(0));
    const uint16x8_t first = vdupq_n_u16(left_class);

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x += 8) {
            int16x8_t v = vld1q_s16(src + x);
            uint16x8_t u = vreinterpretq_u16_s16(v);
            uint16x8_t band = vsubq_u16(depth == 12 ? vshrq_n_u16(u, 7) : vshrq_n_u16(u, 5), first);
            uint16x8_t bytes = vmlaq_n_u16(vdupq_n_u16(0x100), vandq_u16(band, vdupq_n_u16(31)), 0x202);
            uint8x16_t offset = vqtbl1q_u8(table, vreinterpretq_u8_u16(bytes));

            store(dst + x, clip(vaddq_s16(v, vreinterpretq_s16_u8(offset)), depth), FFMIN(width - x, 8));
        }
        dst += dst_stride / 2;
        src += src_stride / 2;
    }
}

#define SAO_BAND(depth)                                                                                         \
static void sao_band_ ## depth(uint8_t *dst, const uint8_t *src, ptrdiff_t dst_stride, ptrdiff_t src_stride,    \
                               const int16_t *offsets, int left_class, int width, int height)                   \
{                                                                                                               \
    sao_band(dst, src, dst_stride, src_stride, offsets, left_class, width, height, depth);                      \
}
SAO_BAND(10)
SAO_BAND(12)

av_cold void ff_hevc_inter_init_high_neon(HEVCDSPContext *c, int bit_depth)
{
#define ASSIGN(to, unfiltered, filtered)                                        \
    do {                                                                        \
        to[i][0][0] = unfiltered;                                               \
        to[i][0][1] = to[i][1][0] = to[i][1][1] = filtered;                     \
    } while (0)
#define ASSIGN_ALL(depth)                                                                       \
    do {                                                                                        \
        for (int i = 0; i < FF_ARRAY_ELEMS(c->put_hevc_qpel); i++) {                            \
            ASSIGN(c->put_hevc_qpel,       whole_put_ ## depth,   luma_put_ ## depth);          \
            ASSIGN(c->put_hevc_qpel_uni,   copy,                  luma_uni_ ## depth);          \
            ASSIGN(c->put_hevc_qpel_uni_w, whole_uni_w_ ## depth, luma_uni_w_ ## depth);        \
            ASSIGN(c->put_hevc_qpel_bi,    whole_bi_ ## depth,    luma_bi_ ## depth);           \
            ASSIGN(c->put_hevc_qpel_bi_w,  whole_bi_w_ ## depth,  luma_bi_w_ ## depth);         \
            ASSIGN(c->put_hevc_epel,       whole_put_ ## depth,   chroma_put_ ## depth);        \
            ASSIGN(c->put_hevc_epel_uni,   copy,                  chroma_uni_ ## depth);        \
            ASSIGN(c->put_hevc_epel_uni_w, whole_uni_w_ ## depth, chroma_uni_w_ ## depth);      \
            ASSIGN(c->put_hevc_epel_bi,    whole_bi_ ## depth,    chroma_bi_ ## depth);         \
            ASSIGN(c->put_hevc_epel_bi_w,  whole_bi_w_ ## depth,  chroma_bi_w_ ## depth);       \
        }                                                                                       \
        for (int i = 0; i < FF_ARRAY_ELEMS(c->sao_band_filter); i++)                            \
            c->sao_band_filter[i] = sao_band_ ## depth;                                         \
    } while (0)

    if (bit_depth == 10)
        ASSIGN_ALL(10);
    else if (bit_depth == 12)
        ASSIGN_ALL(12);
}
