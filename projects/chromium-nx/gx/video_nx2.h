/*
 * video_nx2 - the Switch 2's own video decoder. See video_nx2.c.
 */
#ifndef GX_VIDEO_NX2_H
#define GX_VIDEO_NX2_H

#include "picture.h"
#include "video.h"

struct nx2_video;

/* What nx2_video_send() and nx2_video_receive() say. */
enum {
	NX2_VIDEO_BROKEN = -2,   /* it does not decode this: another decoder is needed */
	NX2_VIDEO_LATER = -1,    /* send: take pictures first; receive: more will come */
	NX2_VIDEO_NONE = 0,      /* receive: nothing, until more is sent */
	NX2_VIDEO_DONE = 1,
};

/* NULL if it does not take such videos; the log says why. ctx has what the
 * container has for the decoder, and gets what the first packet says. */
struct nx2_video *nx2_video_open(int codec, int width, int height, struct AVCodecContext *ctx);
/* A packet, or nothing (size 0) at the end of the video. */
int nx2_video_send(struct nx2_video *v, const uint8_t *data, long size, int64_t pts);
int nx2_video_receive(struct nx2_video *v, struct gx_video_frame *out);
/* The planes of the picture last received, until the next one is asked for. */
int nx2_video_picture(struct nx2_video *v, struct gx_picture *out);
void nx2_video_flush(struct nx2_video *v);
void nx2_video_close(struct nx2_video *v);

#endif
