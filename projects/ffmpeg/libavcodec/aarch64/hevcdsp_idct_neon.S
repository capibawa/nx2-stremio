/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * ARM NEON optimised IDCT functions for HEVC decoding
 * Copyright (c) 2014 Seppo Tomperi <seppo.tomperi@vtt.fi>
 * Copyright (c) 2017 Alexandra Hájková
 *
 * Ported from arm/hevcdsp_idct_neon.S by
 * Copyright (c) 2020 Reimar Döffinger
 * Copyright (c) 2023 J. Dekker <jdek@itanimul.li>
 * Copyright (c) 2023 xu fulong <839789740@qq.com>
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

#include "libavutil/aarch64/asm.S"
#include "neon.S"

const trans, align=4
        .short          64, 83, 64, 36
        .short          89, 75, 50, 18
endconst

function ff_hevc_add_residual_4x4_8_neon, export=1
        ld1             {v0.8h-v1.8h}, [x1]
        ld1             {v2.s}[0], [x0], x2
        ld1             {v2.s}[1], [x0], x2
        ld1             {v2.s}[2], [x0], x2
        ld1             {v2.s}[3], [x0], x2
        sub             x0, x0, x2, lsl #2
        uxtl            v6.8h,  v2.8b
        uxtl2           v7.8h,  v2.16b
        sqadd           v0.8h,  v0.8h, v6.8h
        sqadd           v1.8h,  v1.8h, v7.8h
        sqxtun          v0.8b,  v0.8h
        sqxtun2         v0.16b, v1.8h
        st1             {v0.s}[0], [x0], x2
        st1             {v0.s}[1], [x0], x2
        st1             {v0.s}[2], [x0], x2
        st1             {v0.s}[3], [x0], x2
        ret
endfunc

function ff_hevc_add_residual_8x8_8_neon, export=1
        add             x12, x0, x2
        add             x2, x2, x2
        mov             x3, #8
1:      subs            x3, x3, #2
        ld1             {v2.d}[0], [x0]
        ld1             {v2.d}[1], [x12]
        uxtl            v3.8h,  v2.8b
        ld1             {v0.8h-v1.8h}, [x1], #32
        uxtl2           v2.8h,  v2.16b
        sqadd           v0.8h,  v0.8h, v3.8h
        sqadd           v1.8h,  v1.8h, v2.8h
        sqxtun          v0.8b,  v0.8h
        sqxtun2         v0.16b, v1.8h
        st1             {v0.d}[0], [x0],  x2
        st1             {v0.d}[1], [x12], x2
        bne             1b
        ret
endfunc

function ff_hevc_add_residual_16x16_8_neon, export=1
        mov             x3,  #16
        add             x12, x0, x2
        add             x2,  x2, x2
1:      subs            x3,  x3, #2
        ld1             {v16.16b},     [x0]
        ld1             {v0.8h-v3.8h}, [x1], #64
        ld1             {v19.16b},    [x12]
        uxtl            v17.8h, v16.8b
        uxtl2           v18.8h, v16.16b
        uxtl            v20.8h, v19.8b
        uxtl2           v21.8h, v19.16b
        sqadd           v0.8h,  v0.8h, v17.8h
        sqadd           v1.8h,  v1.8h, v18.8h
        sqadd           v2.8h,  v2.8h, v20.8h
        sqadd           v3.8h,  v3.8h, v21.8h
        sqxtun          v0.8b,  v0.8h
        sqxtun2         v0.16b,  v1.8h
        sqxtun          v1.8b,  v2.8h
        sqxtun2         v1.16b,  v3.8h
        st1             {v0.16b},     [x0], x2
        st1             {v1.16b},    [x12], x2
        bne             1b
        ret
endfunc

function ff_hevc_add_residual_32x32_8_neon, export=1
        add             x12,  x0, x2
        add             x2,  x2, x2
        mov             x3,  #32
1:      subs            x3,  x3, #2
        ld1             {v20.16b, v21.16b}, [x0]
        uxtl            v16.8h,  v20.8b
        uxtl2           v17.8h,  v20.16b
        ld1             {v22.16b, v23.16b}, [x12]
        uxtl            v18.8h,  v21.8b
        uxtl2           v19.8h,  v21.16b
        uxtl            v20.8h,  v22.8b
        ld1             {v0.8h-v3.8h}, [x1], #64
        ld1             {v4.8h-v7.8h}, [x1], #64
        uxtl2           v21.8h,  v22.16b
        uxtl            v22.8h,  v23.8b
        uxtl2           v23.8h,  v23.16b
        sqadd           v0.8h,   v0.8h,   v16.8h
        sqadd           v1.8h,   v1.8h,   v17.8h
        sqadd           v2.8h,   v2.8h,   v18.8h
        sqadd           v3.8h,   v3.8h,   v19.8h
        sqadd           v4.8h,   v4.8h,   v20.8h
        sqadd           v5.8h,   v5.8h,   v21.8h
        sqadd           v6.8h,   v6.8h,   v22.8h
        sqadd           v7.8h,   v7.8h,   v23.8h
        sqxtun          v0.8b,   v0.8h
        sqxtun2         v0.16b,  v1.8h
        sqxtun          v1.8b,   v2.8h
        sqxtun2         v1.16b,  v3.8h
        sqxtun          v2.8b,   v4.8h
        sqxtun2         v2.16b,  v5.8h
        st1             {v0.16b, v1.16b}, [x0],  x2
        sqxtun          v3.8b,   v6.8h
        sqxtun2         v3.16b,  v7.8h
        st1             {v2.16b, v3.16b}, [x12], x2
        bne             1b
        ret
endfunc

.macro add_res bitdepth
function ff_hevc_add_residual_4x4_\bitdepth\()_neon, export=1
        mvni            v21.8h, #((0xFF << (\bitdepth - 8)) & 0xFF), lsl #8
        b               hevc_add_residual_4x4_16_neon
endfunc
function ff_hevc_add_residual_8x8_\bitdepth\()_neon, export=1
        mvni            v21.8h, #((0xFF << (\bitdepth - 8)) & 0xFF), lsl #8
        b               hevc_add_residual_8x8_16_neon
endfunc
function ff_hevc_add_residual_16x16_\bitdepth\()_neon, export=1
        mvni            v21.8h, #((0xFF << (\bitdepth - 8)) & 0xFF), lsl #8
        b               hevc_add_residual_16x16_16_neon
endfunc
function ff_hevc_add_residual_32x32_\bitdepth\()_neon, export=1
        mvni            v21.8h, #((0xFF << (\bitdepth - 8)) & 0xFF), lsl #8
        b               hevc_add_residual_32x32_16_neon
endfunc
.endm

add_res 10
add_res 12

function hevc_add_residual_4x4_16_neon, export=0
        mov             x12,  x0
        ld1             {v0.8h-v1.8h}, [x1]
        ld1             {v2.d}[0], [x12], x2
        ld1             {v2.d}[1], [x12], x2
        ld1             {v3.d}[0], [x12], x2
        sqadd           v0.8h, v0.8h, v2.8h
        ld1             {v3.d}[1], [x12], x2
        movi            v4.8h, #0
        sqadd           v1.8h, v1.8h, v3.8h
        clip            v4.8h, v21.8h, v0.8h, v1.8h
        st1             {v0.d}[0], [x0],  x2
        st1             {v0.d}[1], [x0],  x2
        st1             {v1.d}[0], [x0],  x2
        st1             {v1.d}[1], [x0],  x2
        ret
endfunc

function hevc_add_residual_8x8_16_neon, export=0
        add             x12, x0, x2
        add             x2,  x2, x2
        mov             x3,  #8
        movi            v4.8h, #0
1:      subs            x3,  x3, #2
        ld1             {v0.8h-v1.8h}, [x1], #32
        ld1             {v2.8h}, [x0]
        sqadd           v0.8h, v0.8h, v2.8h
        ld1             {v3.8h}, [x12]
        sqadd           v1.8h, v1.8h, v3.8h
        clip            v4.8h, v21.8h, v0.8h, v1.8h
        st1             {v0.8h}, [x0],  x2
        st1             {v1.8h}, [x12], x2
        bne             1b
        ret
endfunc

function hevc_add_residual_16x16_16_neon, export=0
        mov             x3,  #16
        movi            v20.8h, #0
        add             x12,  x0, x2
        add             x2,  x2, x2
1:      subs            x3,  x3, #2
        ld1             {v16.8h-v17.8h}, [x0]
        ld1             {v0.8h-v3.8h},   [x1], #64
        sqadd           v0.8h, v0.8h, v16.8h
        ld1             {v18.8h-v19.8h}, [x12]
        sqadd           v1.8h, v1.8h, v17.8h
        sqadd           v2.8h, v2.8h, v18.8h
        sqadd           v3.8h, v3.8h, v19.8h
        clip            v20.8h, v21.8h, v0.8h, v1.8h, v2.8h, v3.8h
        st1             {v0.8h-v1.8h}, [x0],  x2
        st1             {v2.8h-v3.8h}, [x12], x2
        bne             1b
        ret
endfunc

function hevc_add_residual_32x32_16_neon, export=0
        mov             x3, #32
        movi            v20.8h, #0
1:      subs            x3, x3, #1
        ld1             {v0.8h -v3.8h},  [x1], #64
        ld1             {v16.8h-v19.8h}, [x0]
        sqadd           v0.8h, v0.8h, v16.8h
        sqadd           v1.8h, v1.8h, v17.8h
        sqadd           v2.8h, v2.8h, v18.8h
        sqadd           v3.8h, v3.8h, v19.8h
        clip            v20.8h, v21.8h, v0.8h, v1.8h, v2.8h, v3.8h
        st1             {v0.8h-v3.8h}, [x0], x2
        bne             1b
        ret
endfunc

.macro tr_4x4 in0, in1, in2, in3, out0, out1, out2, out3, shift
        sshll           v20.4s, \in0, #6
        sshll           v21.4s, \in0, #6
        smull           v22.4s, \in1, v4.h[1]
        smull           v23.4s, \in1, v4.h[3]
        smlal           v20.4s, \in2, v4.h[0] //e0
        smlsl           v21.4s, \in2, v4.h[0] //e1
        smlal           v22.4s, \in3, v4.h[3] //o0
        smlsl           v23.4s, \in3, v4.h[1] //o1

        add             v24.4s, v20.4s, v22.4s
        sub             v20.4s, v20.4s, v22.4s
        add             v22.4s, v21.4s, v23.4s
        sub             v21.4s, v21.4s, v23.4s
        sqrshrn         \out0, v24.4s, #\shift
        sqrshrn         \out3, v20.4s, #\shift
        sqrshrn         \out1, v22.4s, #\shift
        sqrshrn         \out2, v21.4s, #\shift
.endm

.macro idct_4x4 bitdepth
function ff_hevc_idct_4x4_\bitdepth\()_neon, export=1
        ld1             {v0.4h-v3.4h}, [x0]

        movrel          x1, trans
        ld1             {v4.4h}, [x1]

        tr_4x4          v0.4h, v1.4h, v2.4h, v3.4h, v16.4h, v17.4h, v18.4h, v19.4h, 7
        transpose_4x8H  v16, v17, v18, v19, v26, v27, v28, v29

        tr_4x4          v16.4h, v17.4h, v18.4h, v19.4h, v0.4h, v1.4h, v2.4h, v3.4h, 20 - \bitdepth
        transpose_4x8H  v0, v1, v2, v3, v26, v27, v28, v29
        st1             {v0.4h-v3.4h}, [x0]
        ret
endfunc
.endm

.macro sum_sub out, in, c, op, p
  .ifc \op, +
        smlal\p         \out, \in, \c
  .else
        smlsl\p         \out, \in, \c
  .endif
.endm

.macro fixsqrshrn d, dt, n, m
  .ifc \dt, .8h
        sqrshrn2        \d\dt, \n\().4s, \m
  .else
        sqrshrn         \n\().4h, \n\().4s, \m
        mov             \d\().d[0], \n\().d[0]
  .endif
.endm

// uses and clobbers v28-v31 as temp registers
.macro tr_4x4_8 in0, in1, in2, in3, out0, out1, out2, out3, p1, p2
        sshll\p1        v28.4s, \in0, #6
        mov             v29.16b, v28.16b
        smull\p1        v30.4s, \in1, v0.h[1]
        smull\p1        v31.4s, \in1, v0.h[3]
        smlal\p2        v28.4s, \in2, v0.h[0] //e0
        smlsl\p2        v29.4s, \in2, v0.h[0] //e1
        smlal\p2        v30.4s, \in3, v0.h[3] //o0
        smlsl\p2        v31.4s, \in3, v0.h[1] //o1

        add             \out0, v28.4s, v30.4s
        add             \out1, v29.4s, v31.4s
        sub             \out2, v29.4s, v31.4s
        sub             \out3, v28.4s, v30.4s
.endm

.macro transpose_8x8 r0, r1, r2, r3, r4, r5, r6, r7
        transpose_4x8H  \r0, \r1, \r2, \r3, v2, v3, v4, v5
        transpose_4x8H  \r4, \r5, \r6, \r7, v2, v3, v4, v5
.endm

.macro tr_8x4 shift, in0,in0t, in1,in1t, in2,in2t, in3,in3t, in4,in4t, in5,in5t, in6,in6t, in7,in7t, p1, p2
        tr_4x4_8        \in0\in0t, \in2\in2t, \in4\in4t, \in6\in6t, v24.4s, v25.4s, v26.4s, v27.4s, \p1, \p2

        smull\p1        v30.4s, \in1\in1t, v0.h[6]
        smull\p1        v28.4s, \in1\in1t, v0.h[4]
        smull\p1        v29.4s, \in1\in1t, v0.h[5]
        sum_sub         v30.4s, \in3\in3t, v0.h[4], -, \p1
        sum_sub         v28.4s, \in3\in3t, v0.h[5], +, \p1
        sum_sub         v29.4s, \in3\in3t, v0.h[7], -, \p1

        sum_sub         v30.4s, \in5\in5t, v0.h[7], +, \p2
        sum_sub         v28.4s, \in5\in5t, v0.h[6], +, \p2
        sum_sub         v29.4s, \in5\in5t, v0.h[4], -, \p2

        sum_sub         v30.4s, \in7\in7t, v0.h[5], +, \p2
        sum_sub         v28.4s, \in7\in7t, v0.h[7], +, \p2
        sum_sub         v29.4s, \in7\in7t, v0.h[6], -, \p2

        add             v31.4s, v26.4s, v30.4s
        sub             v26.4s, v26.4s, v30.4s
        fixsqrshrn      \in2,\in2t, v31, \shift


        smull\p1        v31.4s, \in1\in1t, v0.h[7]
        sum_sub         v31.4s, \in3\in3t, v0.h[6], -, \p1
        sum_sub         v31.4s, \in5\in5t, v0.h[5], +, \p2
        sum_sub         v31.4s, \in7\in7t, v0.h[4], -, \p2
        fixsqrshrn      \in5,\in5t, v26, \shift


        add             v26.4s, v24.4s, v28.4s
        sub             v24.4s, v24.4s, v28.4s
        add             v28.4s, v25.4s, v29.4s
        sub             v25.4s, v25.4s, v29.4s
        add             v30.4s, v27.4s, v31.4s
        sub             v27.4s, v27.4s, v31.4s

        fixsqrshrn      \in0,\in0t, v26, \shift
        fixsqrshrn      \in7,\in7t, v24, \shift
        fixsqrshrn      \in1,\in1t, v28, \shift
        fixsqrshrn      \in6,\in6t, v25, \shift
        fixsqrshrn      \in3,\in3t, v30, \shift
        fixsqrshrn      \in4,\in4t, v27, \shift
.endm

// Past the last coefficient a block holds only zeros, and col_limit says where:
// from column col_limit on, and in the first four columns from row
// col_limit + 4 on, in each next four from four rows less. Multiplications with
// them are left out. The plain C does so only below the block's size: here a
// block that is full needs a col_limit of twice its size, as the decoder gives.

.macro idct_8x8 bitdepth
function ff_hevc_idct_8x8_\bitdepth\()_neon, export=1
//x0 - coeffs, w1 - col_limit
        mov             x2,  x0
        ld1             {v16.8h-v19.8h}, [x2], #64
        ld1             {v20.8h-v23.8h}, [x2]

        movrel          x2, trans
        ld1             {v0.8h}, [x2]

        tr_8x4          7, v16,.4h, v17,.4h, v18,.4h, v19,.4h, v20,.4h, v21,.4h, v22,.4h, v23,.4h
        cmp             w1, #4
        b.le            1f
        tr_8x4          7, v16,.8h, v17,.8h, v18,.8h, v19,.8h, v20,.8h, v21,.8h, v22,.8h, v23,.8h, 2, 2
1:
        transpose_8x8   v16, v17, v18, v19, v20, v21, v22, v23

        tr_8x4          20 - \bitdepth, v16,.4h, v17,.4h, v18,.4h, v19,.4h, v16,.8h, v17,.8h, v18,.8h, v19,.8h, , 2
        tr_8x4          20 - \bitdepth, v20,.4h, v21,.4h, v22,.4h, v23,.4h, v20,.8h, v21,.8h, v22,.8h, v23,.8h, , 2

        transpose_8x8   v16, v17, v18, v19, v20, v21, v22, v23

        mov             x1,  x0
        st1             {v16.8h-v19.8h}, [x1], #64
        st1             {v20.8h-v23.8h}, [x1]

        ret
endfunc
.endm

// The transforms of 16x16 and 32x32 use SDOT, because the processor has two
// units for it and only one for SMULL and SMLAL. As it multiplies bytes, each
// coefficient is taken as 256 * high + low + 128, where high and low have a
// sign: 128 times the factors' sum is added at the end. Nothing checks here
// that the processor has dot products.

// The factors of one output for the inputs of each group of eight: first those
// for 0, 4, 2, 6 and 1, 5, 3, 7 (even, of 16 inputs), or for 1, 5, 3, 7 of 16
// odd inputs. After them, what 128 comes to when the first 1, 2, 3 or all 4
// registers of inputs are used, or in the even half every other one.
.macro factors half, a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p
        .byte           \a, \b, \c, \d, \e, \f, \g, \h, \i, \j, \k, \l, \m, \n, \o, \p
  .ifc \half, odd
        .fill           4, 4, 128 * (\a + \b + \c + \d)
        .fill           4, 4, 128 * (\a + \b + \c + \d + \e + \f + \g + \h)
        .fill           4, 4, 128 * (\a + \b + \c + \d + \e + \f + \g + \h + \i + \j + \k + \l)
        .fill           4, 4, 128 * (\a + \b + \c + \d + \e + \f + \g + \h + \i + \j + \k + \l + \m + \n + \o + \p)
  .else
        .fill           4, 4, 128 * (\a + \b + \c + \d)
        .fill           4, 4, 128 * (\e + \f + \g + \h)
        .fill           4, 4, 128 * (\a + \b + \c + \d + \i + \j + \k + \l)
        .fill           4, 4, 128 * (\e + \f + \g + \h + \m + \n + \o + \p)
  .endif
.endm

const even_factors, align=4
        factors even,  64,  83,  89,  75,  90,  80,  87,  70,  64,  36,  50,  18,  57,  25,  43,   9
        factors even,  64,  36,  75, -18,  87,   9,  57, -43, -64, -83, -89, -50, -80, -70, -90, -25
        factors even,  64, -36,  50, -89,  80, -70,   9, -87, -64,  83,  18,  75, -25,  90,  57,  43
        factors even,  64, -83,  18, -50,  70, -87, -43,   9,  64, -36,  75, -89,  90, -80,  25, -57
        factors even,  64, -83, -18,  50,  57, -25, -80,  90,  64, -36, -75,  89,  -9,  43, -87,  70
        factors even,  64, -36, -50,  89,  43,  57, -90,  25, -64,  83, -18, -75, -87,   9,  70, -80
        factors even,  64,  36, -75,  18,  25,  90, -70, -80, -64, -83,  89,  50,  43, -57,   9,  87
        factors even,  64,  83, -89, -75,   9,  43, -25, -57,  64,  36, -50, -18,  70,  87, -80, -90
endconst

const odd_factors, align=4
        factors odd,  90,  88,  90,  85,  82,  73,  78,  67,  61,  46,  54,  38,  31,  13,  22,   4
        factors odd,  90,  67,  82,  46,  22, -31,  -4, -54, -73, -90, -85, -88, -78, -38, -61, -13
        factors odd,  88,  31,  67, -13, -54, -90, -82, -78, -46,  38,  -4,  73,  90,  61,  85,  22
        factors odd,  85, -13,  46, -67, -90, -22, -73,  38,  82,  54,  88,  -4, -61, -78, -90, -31
        factors odd,  82, -54,  22, -90, -61,  78,  13,  85,  31, -90, -46, -67,   4,  88,  73,  38
        factors odd,  78, -82,  -4, -73,  13,  67,  85, -22, -88,  31, -61,  90,  54, -90, -38, -46
        factors odd,  73, -90, -31, -22,  78, -38,  67, -90, -13,  61,  82, -46, -88,  85,  -4,  54
        factors odd,  67, -78, -54,  38,  85, -90, -22,   4,  90, -88,  13, -31,  82, -73,  46, -61
        factors odd,  61, -46, -73,  82,  31, -13, -88,  90,  -4,  22, -90,  85, -38,  54, -78,  67
        factors odd,  54,  -4, -85,  88, -46,  82, -61,  13, -90,  67,  38, -78, -22, -31,  90, -73
        factors odd,  46,  38, -90,  54, -90,  61,  31, -88,  22, -85,  67,  13,  73,   4, -82,  78
        factors odd,  38,  73, -88,  -4, -67, -46,  90, -31,  85,  13, -78,  61, -90,  22,  54, -82
        factors odd,  31,  90, -78, -61,   4, -88,  54,  82, -38,  73, -22, -90,  67, -46, -13,  85
        factors odd,  22,  85, -61, -90,  73,  -4, -38,  46, -78, -82,  90,  54, -13,  67, -31, -88
        factors odd,  13,  61, -38, -78,  88,  85, -90, -73,  54,   4, -31,  22, -46, -82,  67,  90
        factors odd,   4,  22, -13, -31,  38,  54, -46, -61,  67,  78, -73, -82,  85,  90, -88, -90
endconst

high0   .req v0
high1   .req v1
high2   .req v2
high3   .req v3
low0    .req v4
low1    .req v5
low2    .req v6
low3    .req v7

// Four inputs of four rows or columns: input a, b, c and d side by side
.macro split i, ac, bd
        trn1            low\i\().16b,  \ac\().16b, \bd\().16b
        trn2            high\i\().16b, \ac\().16b, \bd\().16b
        eor             low\i\().16b,  low\i\().16b, v30.16b
.endm

// first pass: four columns at x5, the inputs are the rows
.macro load_rows i, a, b, c, d, stride
        ldr             d16, [x5, #(\a * \stride)]
        ldr             d17, [x5, #(\b * \stride)]
        ldr             d18, [x5, #(\c * \stride)]
        ldr             d19, [x5, #(\d * \stride)]
        zip1            v16.8h, v16.8h, v18.8h
        zip1            v17.8h, v17.8h, v19.8h
        split           \i, v16, v17
.endm

// second pass: four rows at x5, where the first pass left four columns after
// the other. The even or odd ones of columns 4 * strip to 4 * strip + 3
.macro load_columns uzp, n, strip, size
        ldr             q\n, [x5, #(\strip * \size * 8)]
        ldr             q19, [x5, #(\strip * \size * 8 + 16)]
        \uzp            v\n\().8h, v\n\().8h, v19.8h
.endm

.macro load_pair uzp, i, strip, size
        load_columns    \uzp, 16, (\strip + 0), \size
        load_columns    \uzp, 17, (\strip + 1), \size
        split           \i, v16, v17
.endm

.macro load_even32 i0, i1, strip, stride
  .if \stride
        load_rows       \i0, (\strip * 4 + 0), (\strip * 4 + 8),  (\strip * 4 + 4), (\strip * 4 + 12), \stride
        load_rows       \i1, (\strip * 4 + 2), (\strip * 4 + 10), (\strip * 4 + 6), (\strip * 4 + 14), \stride
  .else
        load_columns    uzp1, 16, (\strip + 0), 32
        load_columns    uzp1, 17, (\strip + 1), 32
    .if \strip + 2 < 2 * groups
        load_columns    uzp1, 18, (\strip + 2), 32
        load_columns    uzp1, 20, (\strip + 3), 32
    .else
        movi            v18.4s, #0
        movi            v20.4s, #0
    .endif
        trn1            v21.8h, v16.8h, v17.8h
        trn2            v22.8h, v16.8h, v17.8h
        trn1            v23.8h, v18.8h, v20.8h
        trn2            v24.8h, v18.8h, v20.8h
        split           \i0, v21, v23
        split           \i1, v22, v24
  .endif
.endm

.macro load_odd32 i, stride
  .if \stride
        load_rows       \i, (\i * 8 + 1), (\i * 8 + 5), (\i * 8 + 3), (\i * 8 + 7), \stride
  .else
        load_pair       uzp2, \i, (\i * 2), 32
  .endif
.endm

.macro load16 i0, i1, strip, stride
  .if \stride
        load_rows       \i0, (\strip * 4 + 0), (\strip * 4 + 4), (\strip * 4 + 2), (\strip * 4 + 6), \stride
        load_rows       \i1, (\strip * 4 + 1), (\strip * 4 + 5), (\strip * 4 + 3), (\strip * 4 + 7), \stride
  .else
        load_pair       uzp1, \i0, \strip, 16
        load_pair       uzp2, \i1, \strip, 16
  .endif
.endm

.macro add_inputs n, i
        sdot            v17.4s, high\i\().16b, v16.4b[\i]
        sdot            v\n\().4s, low\i\().16b, v16.4b[\i]
.endm

// v\n: the sum over the inputs in the registers i, with the factors in v16
.macro sum n, bias, i:vararg
        ldr             q\n, [x9, #(16 * \bias)]
        movi            v17.4s, #0
  .irp r, \i
        add_inputs      \n, \r
  .endr
        mla             v\n\().4s, v17.4s, v31.4s
.endm

.macro sum_even e, o
        ldr             q16, [x9]
  .if groups > 2
        sum             \e, 3, 0, 2
        sum             \o, 4, 1, 3
  .else
        sum             \e, 1, 0
        sum             \o, 2, 1
  .endif
        add             x9, x9, #80
.endm

.macro sum_odd o
        ldr             q16, [x9]
  .if groups == 4
        sum             \o, 4, 0, 1, 2, 3
  .elseif groups == 3
        sum             \o, 3, 0, 1, 2
  .elseif groups == 2
        sum             \o, 2, 0, 1
  .else
        sum             \o, 1, 0
  .endif
        add             x9, x9, #80
.endm

.macro transpose_store a, b, at, step, size
        zip1            v20.8h, v\a\().8h, v\b\().8h
        zip2            v21.8h, v\a\().8h, v\b\().8h
        zip1            v\a\().8h, v20.8h, v21.8h
        zip2            v\b\().8h, v20.8h, v21.8h
        add             x3, \at, #(\size * 2)
        str             d\b, [\at, #(\size * 4)]
        str             d\a, [\at], #\step
        st1             {v\a\().d}[1], [x3], x7
        st1             {v\b\().d}[1], [x3]
.endm

// four outputs from the front and four from the back: v20-v23 +- v24-v27
.macro output shift, size, stride
        add             v16.4s, v20.4s, v24.4s
        add             v28.4s, v21.4s, v25.4s
        add             v17.4s, v22.4s, v26.4s
        add             v29.4s, v23.4s, v27.4s
        sub             v18.4s, v23.4s, v27.4s
        sub             v22.4s, v22.4s, v26.4s
        sub             v19.4s, v21.4s, v25.4s
        sub             v20.4s, v20.4s, v24.4s
        sqrshrn         v16.4h, v16.4s, #\shift
        sqrshrn         v17.4h, v17.4s, #\shift
        sqrshrn         v18.4h, v18.4s, #\shift
        sqrshrn         v19.4h, v19.4s, #\shift
        sqrshrn2        v16.8h, v28.4s, #\shift
        sqrshrn2        v17.8h, v29.4s, #\shift
        sqrshrn2        v18.8h, v22.4s, #\shift
        sqrshrn2        v19.8h, v20.4s, #\shift
  .if \stride
        stp             q16, q17, [x11], #32
        stp             q18, q19, [x12], #-32
  .else
        transpose_store 16, 17, x11, 8, \size
        transpose_store 18, 19, x12, -8, \size
  .endif
.endm

.macro tr_16x4_groups g, shift, stride
\g:
    .set groups, 2 * \g         // of the 32 point transform, whose even half this is
        load16          0, 1, 0, \stride
    .if \g > 1
        load16          2, 3, 2, \stride
    .endif
1\g:
        sum_even        20, 24
        sum_even        21, 25
        sum_even        22, 26
        sum_even        23, 27
        output          \shift, 16, \stride
        subs            w10, w10, #1
        b.ne            1\g\()b
        ret
.endm

.macro tr_32x4_groups g, shift, stride
\g:
    .set groups, \g
        load_even32     0, 1, 0, \stride
    .if \g > 2
        load_even32     2, 3, 4, \stride
    .endif
1\g:
        sum_even        20, 24
        sum_even        21, 25
        sum_even        22, 26
        sum_even        23, 27
        add             v16.4s, v20.4s, v24.4s
        add             v17.4s, v21.4s, v25.4s
        add             v18.4s, v22.4s, v26.4s
        add             v19.4s, v23.4s, v27.4s
        sub             v20.4s, v20.4s, v24.4s
        sub             v21.4s, v21.4s, v25.4s
        sub             v22.4s, v22.4s, v26.4s
        sub             v23.4s, v23.4s, v27.4s
        stp             q16, q17, [x1], #32
        stp             q18, q19, [x1], #32
        stp             q21, q20, [x3], #-32
        stp             q23, q22, [x3], #-32
        subs            w10, w10, #1
        b.ne            1\g\()b

        load_odd32      0, \stride
    .if \g > 1
        load_odd32      1, \stride
    .endif
    .if \g > 2
        load_odd32      2, \stride
    .endif
    .if \g > 3
        load_odd32      3, \stride
    .endif
        movrel          x9, odd_factors
        mov             x1, sp
        mov             w10, #4
2\g:
        sum_odd         24
        sum_odd         25
        sum_odd         26
        sum_odd         27
        ldp             q20, q21, [x1], #32
        ldp             q22, q23, [x1], #32
        output          \shift, 32, \stride
        subs            w10, w10, #1
        b.ne            2\g\()b
        ret
.endm

// Four columns of inputs at x5 (first pass, with the stride of the rows), or
// four rows (second pass, no stride), to x11. In the first eight inputs, or in
// w13 times as many, there may be more than zeros.
.macro tr_16x4 name, shift, stride
function func_tr_16x4_\name
        movrel          x9, even_factors
        mov             w10, #2
        cmp             w13, #1
        b.gt            2f
        tr_16x4_groups  1, \shift, \stride
        tr_16x4_groups  2, \shift, \stride
endfunc
.endm

.macro tr_32x4 name, shift, stride
function func_tr_32x4_\name
        movrel          x9, even_factors
        mov             w10, #2
        mov             x1, sp
        add             x3, sp, #(256 - 32)
        cmp             w13, #2
        b.lt            1f
        b.eq            2f
        cmp             w13, #3
        b.eq            3f
        tr_32x4_groups  4, \shift, \stride
        tr_32x4_groups  3, \shift, \stride
        tr_32x4_groups  2, \shift, \stride
        tr_32x4_groups  1, \shift, \stride
endfunc
.endm

.macro idct size, bitdepth
function ff_hevc_idct_\size\()x\size\()_\bitdepth\()_neon, export=1
//x0 - coeffs, w1 - col_limit
        mov             x15, x30
        sub             sp,  sp,  #(\size * \size * 2 + 256)
        movi            v30.16b, #128
        movi            v31.4s, #1, lsl #8
        mov             x5,  x0
        add             x6,  sp, #256
        mov             w2,  #(\size / 8)
        add             w14, w1, #7
        lsr             w14, w14, #3
        cmp             w14, w2
        csel            w14, w14, w2, lt        // eights of columns
        lsl             w8,  w14, #1
        add             w4,  w1, #(4 + 7)
1:
        lsr             w13, w4, #3
        cmp             w13, w2
        csel            w13, w13, w2, lt
        mov             x11, x6
        add             x12, x6, #(\size * 8 - 32)
        bl              func_tr_\size\()x4_firstpass
        sub             w4,  w4, #4
        add             x5,  x5, #8
        add             x6,  x6, #(\size * 8)
        subs            w8,  w8, #1
        b.ne            1b

        mov             w13, w14
        add             x5,  sp, #256
        mov             x7,  #(\size * 4)
        mov             w8,  #(\size / 4)
2:
        mov             x11, x0
        add             x12, x0, #(\size * 2 - 8)
        bl              func_tr_\size\()x4_secondpass_\bitdepth
        add             x5,  x5, #32
        add             x0,  x0, #(\size * 8)
        subs            w8,  w8, #1
        b.ne            2b

        add             sp,  sp,  #(\size * \size * 2 + 256)
        ret             x15
endfunc
.endm

idct_4x4 8
idct_4x4 10
idct_4x4 12

idct_8x8 8
idct_8x8 10
idct_8x8 12

ENABLE_DOTPROD

tr_16x4 firstpass, 7, 32
tr_16x4 secondpass_8, 20 - 8, 0
tr_16x4 secondpass_10, 20 - 10, 0
tr_16x4 secondpass_12, 20 - 12, 0

tr_32x4 firstpass, 7, 64
tr_32x4 secondpass_8, 20 - 8, 0
tr_32x4 secondpass_10, 20 - 10, 0
tr_32x4 secondpass_12, 20 - 12, 0

.irp bitdepth, 8, 10, 12
idct 16, \bitdepth
idct 32, \bitdepth
.endr

DISABLE_DOTPROD

.macro tr4_luma_shift r0, r1, r2, r3, shift
        saddl           v0.4s, \r0, \r2         // c0 = src0 + src2
        saddl           v1.4s, \r2, \r3         // c1 = src2 + src3
        ssubl           v2.4s, \r0, \r3         // c2 = src0 - src3
        smull           v3.4s, \r1, v21.4h      // c3 = 74 * src1

        saddl           v7.4s, \r0, \r3         // src0 + src3
        ssubw           v7.4s, v7.4s, \r2       // src0 - src2 + src3
        mul             v7.4s, v7.4s, v18.4s    // dst2 = 74 * (src0 - src2 + src3)

        mul             v5.4s, v0.4s, v19.4s    // 29 * c0
        mul             v6.4s, v1.4s, v20.4s    // 55 * c1
        add             v5.4s, v5.4s, v6.4s     // 29 * c0 + 55 * c1
        add             v5.4s, v5.4s, v3.4s     // dst0 = 29 * c0 + 55 * c1 + c3

        mul             v1.4s, v1.4s, v19.4s    // 29 * c1
        mul             v6.4s, v2.4s, v20.4s    // 55 * c2
        sub             v6.4s, v6.4s, v1.4s     // 55 * c2 - 29 * c1
        add             v6.4s, v6.4s, v3.4s     // dst1 = 55 * c2 - 29 * c1 + c3

        mul             v0.4s, v0.4s, v20.4s    // 55 * c0
        mul             v2.4s, v2.4s, v19.4s    // 29 * c2
        add             v0.4s, v0.4s, v2.4s     // 55 * c0 + 29 * c2
        sub             v0.4s, v0.4s, v3.4s     // dst3 = 55 * c0 + 29 * c2 - c3

        sqrshrn         \r0, v5.4s, \shift
        sqrshrn         \r1, v6.4s, \shift
        sqrshrn         \r2, v7.4s, \shift
        sqrshrn         \r3, v0.4s, \shift
.endm

.macro transform_luma_4x4 bitdepth
function ff_hevc_transform_luma_4x4_neon_\bitdepth, export=1
        ld1             {v28.4h-v31.4h}, [x0]
        movi            v18.4s, #74
        movi            v19.4s, #29
        movi            v20.4s, #55
        movi            v21.4h, #74

        tr4_luma_shift  v28.4h, v29.4h, v30.4h, v31.4h, #7
        transpose_4x4H  v28, v29, v30, v31, v22, v23, v24, v25

        tr4_luma_shift  v28.4h, v29.4h, v30.4h, v31.4h, #(20 - \bitdepth)
        transpose_4x4H  v28, v29, v30, v31, v22, v23, v24, v25

        st1             {v28.4h-v31.4h}, [x0]
        ret
endfunc
.endm

transform_luma_4x4 8
transform_luma_4x4 10
transform_luma_4x4 12

.macro idct_8x8_dc_store offset
.irp    i, 0x0, 0x20, 0x40, 0x60
        stp             q0, q0, [x0, #(\offset + \i)]
.endr
.endm

.macro idct_16x16_dc_store
.irp    index, 0x0, 0x80, 0x100, 0x180
        idct_8x8_dc_store offset=\index
.endr
.endm

// void ff_hevc_idct_NxN_dc_DEPTH_neon(int16_t *coeffs)
.macro idct_dc size
function ff_hevc_idct_\size\()x\size\()_dc_10_neon, export=1
        ldrsh           w1, [x0]
        add             w1, w1, #1
        asr             w1, w1, #1
        add             w1, w1, #(1 << (13 - 10))
        asr             w1, w1, #(14 - 10)
        b               2f
endfunc

function ff_hevc_idct_\size\()x\size\()_dc_12_neon, export=1
        ldrsh           w1, [x0]
        add             w1, w1, #1
        asr             w1, w1, #1
        add             w1, w1, #(1 << (13 - 12))
        asr             w1, w1, #(14 - 12)
        b               2f
endfunc

function ff_hevc_idct_\size\()x\size\()_dc_8_neon, export=1
        ldrsh           w1, [x0]
        add             w1, w1, #1
        asr             w1, w1, #1
        add             w1, w1, #(1 << (13 - 8))
        asr             w1, w1, #(14 - 8)
2:
        dup             v0.8h, w1
.if \size < 8
        stp             q0, q0, [x0]
.elseif \size < 16
        idct_8x8_dc_store 0x0
.elseif \size < 32
        idct_16x16_dc_store
.else
        add             x2, x0, #(32 * 32 * 2)
1:
        idct_16x16_dc_store
        add             x0, x0, #(16 * 16 * 2)
        cmp             x0, x2
        b.lt            1b
.endif
        ret
endfunc
.endm

idct_dc 4
idct_dc 8
idct_dc 16
idct_dc 32
