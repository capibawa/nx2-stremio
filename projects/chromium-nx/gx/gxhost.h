/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gxhost - what a program of the guest can ask of the host directly: sound,
 * pictures behind its window, decoded videos, the start screen, and the app on the SD card. Such a program is linked with
 * libgxhost.so (guest/gxhost.c). Nothing here or there comes from another
 * project, so that programs under the GPL's version 3 can use it too.
 */
#ifndef GXHOST_H
#define GXHOST_H

#include <stdint.h>

/* The numbers of colours, the same as FFmpeg's (AVCOL_...). 0 and 2 stand for
 * "not known". */
enum { GX_BT709 = 1, GX_BT601 = 5, GX_BT2020 = 9, GX_BT2020_CL = 10, GX_PQ = 16, GX_HLG = 18 };

/*
 * Sound, 48000 frames a second, 16 bits a sample.
 *
 * open gives the stream's number, or -1. write says how many frames were taken,
 * queued how many are still to be played. drop forgets those.
 */
long gx_audio_stream_open(long rate, long channels);
long gx_audio_stream_write(long id, const void *frames, long count);
long gx_audio_stream_queued(long id);
void gx_audio_stream_drop(long id);
void gx_audio_stream_pause(long id, long paused);
void gx_audio_stream_close(long id);

/*
 * Pictures behind the window, 8 bits. U and V have half the width and height:
 * each in a plane of its own (uv_step 1), or in turns in one (uv_step 2).
 */
struct gx_colours {
	int32_t full_range, space, transfer, primaries;
};
struct gx_picture {
	const uint8_t *y, *u, *v;
	int32_t y_stride, uv_stride, uv_step;
	int32_t width, height;
	struct gx_colours colours;
};
/* Copies the picture and shows it after the last one. One thread at a time. */
long gx_picture_show(const struct gx_picture *in);
/* Where in the window pictures go, in its units. An empty place also forgets
 * the pictures that there are. */
void gx_picture_place(long left, long top, long right, long bottom);

/*
 * Videos.
 */
enum { GX_VIDEO_H264, GX_VIDEO_VP9, GX_VIDEO_AV1, GX_VIDEO_VP8, GX_VIDEO_HEVC, GX_VIDEO_MPEG4, GX_VIDEO_CODECS };
struct gx_video_frame {
	int32_t width, height;
	int64_t pts;
	int32_t key;    /* can be decoded without any other */
	int32_t range, primaries, transfer, space;
};
long gx_video_available(void);
/* The decoder's number, or -1. width and height are the largest to come,
 * extradata is what the container has for the decoder (H.264: SPS and PPS, each
 * after a start code). */
long gx_video_open(long codec, long width, long height, const uint8_t *extradata, long size);
/* What the container says of a video: its colours, for those that the stream
 * itself does not name, and by how many degrees, clockwise, its pictures are
 * turned when they are shown (not when they are copied). For before the first
 * packet. */
void gx_video_describe(long handle, const struct gx_colours *colours, long degrees);
/* Gives a packet, or the end with size 0. 0: taken. 1: not taken, pictures have
 * to be received first. 2: taken, and more are welcome before that. -1: it is
 * no good. */
long gx_video_send(long handle, const uint8_t *data, long size, int64_t pts);
/* 0: no picture until more is sent. 1: here is one. 2: one is on its way. */
long gx_video_receive(long handle, struct gx_video_frame *out);
/* The picture received last: copied, or shown behind the window. */
long gx_video_copy(long handle, uint8_t *y, long y_stride, uint8_t *u, long u_stride, uint8_t *v, long v_stride);
/* on_time: 1 if it was wanted for exactly now, -1 for a time that is past, 0 if the player did not say. */
long gx_video_show(long handle, long on_time);
/* The player threw it away: it is late, or from before the place it jumped to. */
void gx_video_drop(long handle);
void gx_video_flush(long handle);
void gx_video_close(long handle);

/*
 * The start screen, which is there until the program has a window.
 */
/* What is being done, and after an empty line more about it; how much of it is
 * done, in hundredths (-1: not known). */
void gx_start_say(const char *text, long done);
/* Says what went wrong, and after an empty line what to do. Waits for A (1), if
 * trying again may help, or + (0). */
long gx_start_ask(const char *text, int again);
/* Reads from Stremio's app if the user put it on the SD card, as
 * /switch/nx2-stremio/stremio.apk: at most size bytes, from the byte at on.
 * Gives how many it read, or -1 if there is no such file or it cannot be read.
 * One thread at a time. */
long gx_card_app(void *data, long size, long at);

#endif
