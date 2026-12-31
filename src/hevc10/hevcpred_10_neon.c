/* SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * HEVC intra prediction for pictures of 10 bits, with NEON.
 *
 * FFmpeg has it for 8 bits only. What it gives is the same as what the plain C
 * of pred_template.c gives (trtest.c). With pixels of 10 bits all sums fit into
 * 16 bits, with 12 bits they would not.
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
#include "libavcodec/hevc/pred.h"

void ff_hevc_pred_init_10_neon(HEVCPredContext *hpc);

#define MAX_SIZE 32

/* Eight pixels are always read, past the end of a row too: the decoder's arrays
 * of neighbours have room for that. Of a block 4 wide only four are written. */
static av_always_inline void store(uint16_t *dst, uint16x8_t v, const int size)
{
    if (size == 4)
        vst1_u16(dst, vget_low_u16(v));
    else
        vst1q_u16(dst, v);
}

/* x, x + 1, ... x + 7 */
static av_always_inline uint16x8_t count_from(int x)
{
    static const uint16_t first[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

    return vaddq_u16(vld1q_u16(first), vdupq_n_u16(x));
}

static av_always_inline void pred_planar(uint8_t *_dst, const uint8_t *_top, const uint8_t *_left,
                                         ptrdiff_t stride, const int log2_size)
{
    uint16_t *dst        = (uint16_t *)_dst;
    const uint16_t *top  = (const uint16_t *)_top;
    const uint16_t *left = (const uint16_t *)_left;
    const int size       = 1 << log2_size;

    for (int x = 0; x < size; x += 8) {
        const uint16x8_t above   = vld1q_u16(top + x);
        const uint16x8_t to_left = vsubq_u16(vdupq_n_u16(size - 1), count_from(x));
        /* The sum without what the left neighbour adds, and how much it grows from row to row. */
        const uint16x8_t growth  = vsubq_u16(vdupq_n_u16(left[size]), above);
        uint16x8_t sum = vmlaq_n_u16(vmulq_n_u16(above, size), count_from(x + 1), top[size]);

        for (int y = 0; y < size; y++) {
            sum = vaddq_u16(sum, growth);
            store(dst + y * stride + x,
                  vrshlq_u16(vmlaq_n_u16(sum, to_left, left[y]), vdupq_n_s16(-(log2_size + 1))), size);
        }
    }
}

static void pred_dc(uint8_t *_dst, const uint8_t *_top, const uint8_t *_left,
                    ptrdiff_t stride, int log2_size, int c_idx)
{
    uint16_t *dst        = (uint16_t *)_dst;
    const uint16_t *top  = (const uint16_t *)_top;
    const uint16_t *left = (const uint16_t *)_left;
    const int size       = 1 << log2_size;
    int dc               = size;

    for (int i = 0; i < size; i += 4)
        dc += vaddv_u16(vadd_u16(vld1_u16(top + i), vld1_u16(left + i)));
    dc >>= log2_size + 1;

    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x += 4)
            vst1_u16(dst + y * stride + x, vdup_n_u16(dc));

    if (c_idx == 0 && size < 32) {
        for (int x = 0; x < size; x += 4)
            vst1_u16(dst + x, vshr_n_u16(vadd_u16(vld1_u16(top + x), vdup_n_u16(3 * dc + 2)), 2));
        for (int y = 1; y < size; y++)
            dst[y * stride] = (left[y] + 3 * dc + 2) >> 2;
        dst[0] = (left[0] + 2 * dc + top[0] + 2) >> 2;
    }
}

static av_always_inline void transpose_8x8(uint16_t *dst, ptrdiff_t stride, const uint16_t *src, ptrdiff_t src_stride)
{
    uint16x8_t a[8], b[8];

    for (int i = 0; i < 8; i++)
        a[i] = vld1q_u16(src + i * src_stride);
    /* Rows that are 4, then 2, then 1 apart. */
    for (int i = 0; i < 4; i++) {
        b[2 * i]     = vzip1q_u16(a[i], a[i + 4]);
        b[2 * i + 1] = vzip2q_u16(a[i], a[i + 4]);
    }
    for (int i = 0; i < 4; i++) {
        a[2 * i]     = vzip1q_u16(b[i], b[i + 4]);
        a[2 * i + 1] = vzip2q_u16(b[i], b[i + 4]);
    }
    for (int i = 0; i < 4; i++) {
        vst1q_u16(dst + 2 * i * stride,       vzip1q_u16(a[i], a[i + 4]));
        vst1q_u16(dst + (2 * i + 1) * stride, vzip2q_u16(a[i], a[i + 4]));
    }
}

/* src holds the block without gaps. */
static av_always_inline void transpose(uint16_t *dst, ptrdiff_t stride, const uint16_t *src, const int size)
{
    if (size == 4) {
        const uint16x4x4_t columns = vld4_u16(src);

        for (int y = 0; y < 4; y++)
            vst1_u16(dst + y * stride, columns.val[y]);
    } else {
        for (int y = 0; y < size; y += 8)
            for (int x = 0; x < size; x += 8)
                transpose_8x8(dst + y * stride + x, stride, src + x * size + y, size);
    }
}

/* The modes from 18 on, which go along the row above. */
static av_always_inline void angular_rows(uint16_t *dst, ptrdiff_t stride, const uint16_t *top, const uint16_t *left,
                                          const int edge, const int mode, const int size)
{
    static const int8_t angles[] = { -32, -26, -21, -17, -13, -9, -5, -2, 0, 2, 5, 9, 13, 17, 21, 26, 32 };
    static const int16_t inverse_angles[] = { -256, -315, -390, -482, -630, -910, -1638, -4096 };
    const int angle     = angles[mode - 18];
    const int last      = (size * angle) >> 5;
    const uint16_t *ref = top - 1;
    uint16_t extended[2 * MAX_SIZE + 1];

    /* To the left of the row above it goes on with the column on the left. */
    if (last < -1) {
        uint16_t *corner = extended + size;

        memcpy(corner, ref, (size + 1) * sizeof(*ref));
        for (int x = last; x < 0; x++)
            corner[x] = left[-1 + ((x * inverse_angles[mode - 18] + 128) >> 8)];
        ref = corner;
    }

    for (int y = 0; y < size; y++) {
        const uint16_t *near = ref + 1 + (((y + 1) * angle) >> 5);
        const int fact       = ((y + 1) * angle) & 31;

        if (!fact) {
            memcpy(dst + y * stride, near, size * sizeof(*near));
            continue;
        }
        for (int x = 0; x < size; x += 8) {
            const int16x8_t a = vreinterpretq_s16_u16(vld1q_u16(near + x));
            const int16x8_t b = vreinterpretq_s16_u16(vld1q_u16(near + x + 1));

            store(dst + y * stride + x,
                  vreinterpretq_u16_s16(vrsraq_n_s16(a, vmulq_n_s16(vsubq_s16(b, a), fact), 5)), size);
        }
    }

    if (edge && angle == 0)
        for (int y = 0; y < size; y++)
            dst[y * stride] = av_clip_uintp2(top[0] + ((left[y] - left[-1]) >> 1), 10);
}

/* The others are the same along the column on the left, with rows and columns
 * exchanged: mode 17 is 19, 10 is 26 and 2 is 34. */
static av_always_inline void pred_angular(uint8_t *_dst, const uint8_t *_top, const uint8_t *_left,
                                          ptrdiff_t stride, int c_idx, int mode, const int size)
{
    uint16_t *dst        = (uint16_t *)_dst;
    const uint16_t *top  = (const uint16_t *)_top;
    const uint16_t *left = (const uint16_t *)_left;
    const int edge       = c_idx == 0 && size < 32;

    if (mode >= 18) {
        angular_rows(dst, stride, top, left, edge, mode, size);
    } else {
        uint16_t columns[MAX_SIZE * MAX_SIZE];

        angular_rows(columns, size, left, top, edge, 36 - mode, size);
        transpose(dst, stride, columns, size);
    }
}

/* p[-1] + 2 * p[0] + p[1], rounded, by four */
static av_always_inline uint16x8_t smooth(const uint16_t *p)
{
    return vrhaddq_u16(vhaddq_u16(vld1q_u16(p - 1), vld1q_u16(p + 1)), vld1q_u16(p));
}

static void ref_filter_3tap(uint8_t *_filtered_left, uint8_t *_filtered_top,
                            const uint8_t *_left, const uint8_t *_top, int size)
{
    uint16_t *filtered_left = (uint16_t *)_filtered_left;
    uint16_t *filtered_top  = (uint16_t *)_filtered_top;
    const uint16_t *left    = (const uint16_t *)_left;
    const uint16_t *top     = (const uint16_t *)_top;
    const int n             = 2 * size;

    for (int i = 0; i < n; i += 8) {
        vst1q_u16(filtered_left + i, smooth(left + i));
        vst1q_u16(filtered_top + i, smooth(top + i));
    }
    filtered_left[n - 1] = left[n - 1];
    filtered_top[n - 1]  = top[n - 1];
    filtered_left[-1]    =
    filtered_top[-1]     = (left[0] + 2 * left[-1] + top[0] + 2) >> 2;
}

/* A straight line from the corner to the last of the 64 neighbours. */
static av_always_inline void line(uint16_t *dst, int from, int to)
{
    for (int i = 0; i < 64; i += 8) {
        const uint16x8_t far = count_from(i + 1);

        vst1q_u16(dst + i, vrshrq_n_u16(vmlaq_n_u16(vmulq_n_u16(vsubq_u16(vdupq_n_u16(64), far), from), far, to), 6));
    }
}

static void ref_filter_strong(uint8_t *_filtered_top, uint8_t *_left, const uint8_t *_top)
{
    uint16_t *filtered_top = (uint16_t *)_filtered_top;
    uint16_t *left         = (uint16_t *)_left;
    const uint16_t *top    = (const uint16_t *)_top;

    filtered_top[-1] = top[-1];
    line(filtered_top, top[-1], top[63]);
    line(left, left[-1], left[63]);
}

#define BLOCK_SIZE(i, log2_size)                                                \
static void pred_planar_ ## i(uint8_t *dst, const uint8_t *top,                 \
                              const uint8_t *left, ptrdiff_t stride)            \
{                                                                               \
    pred_planar(dst, top, left, stride, log2_size);                             \
}                                                                               \
static void pred_angular_ ## i(uint8_t *dst, const uint8_t *top,                \
                               const uint8_t *left, ptrdiff_t stride,           \
                               int c_idx, int mode)                             \
{                                                                               \
    pred_angular(dst, top, left, stride, c_idx, mode, 1 << log2_size);          \
}

BLOCK_SIZE(0, 2)
BLOCK_SIZE(1, 3)
BLOCK_SIZE(2, 4)
BLOCK_SIZE(3, 5)

av_cold void ff_hevc_pred_init_10_neon(HEVCPredContext *hpc)
{
    hpc->pred_dc         = pred_dc;
    hpc->pred_planar[0]  = pred_planar_0;
    hpc->pred_planar[1]  = pred_planar_1;
    hpc->pred_planar[2]  = pred_planar_2;
    hpc->pred_planar[3]  = pred_planar_3;
    hpc->pred_angular[0] = pred_angular_0;
    hpc->pred_angular[1] = pred_angular_1;
    hpc->pred_angular[2] = pred_angular_2;
    hpc->pred_angular[3] = pred_angular_3;
    hpc->ref_filter_3tap[0] =
    hpc->ref_filter_3tap[1] =
    hpc->ref_filter_3tap[2] = ref_filter_3tap;
    hpc->ref_filter_strong  = ref_filter_strong;
}
