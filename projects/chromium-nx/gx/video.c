/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * video - videos decoded by the host, for a guest that would do it itself.
 *
 * A browser decodes video with a copy of FFmpeg it carries, on the processor;
 * the Switch has a decoder in hardware and an FFmpeg of its own that drives
 * it (the "nvtegra" device). The guest's decoder is taken over where it is
 * handed its packets (guest/video.c): they come here, are decoded by the
 * host's FFmpeg, in hardware where it can, and the pictures are copied back
 * into the buffers the guest's player gave for them. The Switch 2's hardware
 * is not FFmpeg's to drive: video_nx2.c does.
 *
 * These are functions of the host for the guest (host_symbol()), called on
 * the host's side of things: nothing here calls back into the guest.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <malloc.h>
#include "gx.h"
#include "video.h"
#include "picture.h"
#ifdef __SWITCH2__
#include "video_nx2.h"
#endif

#define MAX_DECODERS 8
#define MAX_WAITING 32
#ifdef __SWITCH2__
/* HEVC is left to the processor there, which has six cores; a third more
 * threads than that, for they wait for each other. */
#define FFMPEG_THREADS 8
#else
#define FFMPEG_THREADS 4
#endif
/* What FFmpeg's own thread is given ahead, and what it has ready ahead: a
 * third of a second of a film, 200 MB in 4K. */
#define MAX_PACKETS 8
#define PICTURES_AHEAD 8
#define PICTURE_WAIT_NS 10000000

struct decoder {
	AVCodecContext *ctx;                   /* NULL when the slot is free */
	const AVCodec *codec;
#ifdef __SWITCH2__
	struct nx2_video *nx2;                 /* NULL: FFmpeg decodes */
	/* The hardware passes over all there is before an IDR picture. A video
	 * resumed in the middle may start with another whole picture and be long
	 * without one of those: FFmpeg bridges the gap. */
	int fresh, bridging;                   /* fresh: opened or flushed, no picture since */
	int bridged;
#endif
	AVFrame *waiting[MAX_WAITING];         /* decoded, not asked for yet */
	int head, count;
	AVFrame *current;                      /* the one last handed out */
	AVFrame *plain;                        /* it, out of the hardware's memory */
	int hardware, drained;
	long pictures;
	struct gx_colours said, colours;       /* gx_video_describe(); of the picture last handed out */
	int turned;                            /* in quarters */

	/* Without any hardware FFmpeg works ahead on a thread of its own: some
	 * pictures take it long, and those before them are to be shown on time
	 * meanwhile. */
	enum { NO_THREAD, WORKING, LEAVING } thread;
	struct host_lock *lock;                /* all below, and `waiting` */
	struct host_cond *wanted, *done;       /* the thread's work, and some of it done */
	AVPacket *packets[MAX_PACKETS];        /* an empty one: the end of the video */
	int first_packet, packet_count, busy;
	int waited;                            /* for the picture handed out next */
	/* For keep_up(): */
	int shown;                             /* one was, when it was due */
	int64_t shown_ns, shown_pts;
	int late;                              /* so many were shown after their time before that */
	uint64_t idle_ns;                      /* that the thread had nothing to do */
	int64_t takes_ns;                      /* from a packet to its picture without those, about the average of the last 4 */
};

static struct decoder decoders[MAX_DECODERS];
static struct host_lock *lock;                 /* which slots are free, and `live_decoders` */
static struct host_cond *freed;                /* one of them, by a decoder's own thread */
/* Where the time goes, for video_report(): pictures handed to the guest, and
 * the time spent decoding them (waiting for the hardware included) and
 * copying them out. */
static uint64_t copied, decode_ns, copy_ns, slowest_decode_ns, slowest_copy_ns;
/* Of FFmpeg's own thread: pictures that were not ready when they were wanted,
 * and those without smoothing and those left out (keep_up()). */
static unsigned not_ready, not_smooth, left_out;
static uint64_t large_at;

uint64_t video_large_at(void)
{
	return __atomic_load_n(&large_at, __ATOMIC_RELAXED);
}

/* Decoders open, and what the host's heap had when one opened or closed: a
 * browser's heap was seen to grow with every video it opened. */
static int live_decoders;

static void say_decoders(const char *what, long handle)
{
	struct mallinfo mi = mallinfo();

	host_log("gx: video: decoder %ld %s, %d open; the heap has %lu MB in use\n", handle, what,
		 live_decoders, (unsigned long)(mi.uordblks >> 20));
}

static void complain(const char *what, int error)
{
	static int said;
	char text[96] = "";

	if (said < 12 && ++said) {
		av_strerror(error, text, sizeof(text));
		host_log("gx: video: %s: %s\n", what, text);
	}
}

void video_report(void)
{
	static uint64_t last;
	uint64_t count = copied - last;

	if (!count)
		return;
	last = copied;
	host_log("gx: video: %lu pictures; each %lu us to decode (%lu at most), %lu us to copy (%lu at most)\n",
		 (unsigned long)count, (unsigned long)(decode_ns / count / 1000),
		 (unsigned long)(slowest_decode_ns / 1000), (unsigned long)(copy_ns / count / 1000),
		 (unsigned long)(slowest_copy_ns / 1000));
	decode_ns = copy_ns = slowest_decode_ns = slowest_copy_ns = 0;
	if (not_ready)
		host_log("gx: video: %u pictures were not ready when they were wanted, %u are not smoothed, %u were left out\n",
			 not_ready, not_smooth, left_out);
	not_ready = not_smooth = left_out = 0;
}

#if defined(__SWITCH__) && !defined(__SWITCH2__)
static enum AVPixelFormat pick_format(AVCodecContext *ctx, const enum AVPixelFormat *formats)
{
	/* The hardware's own kind of picture if it is offered. */
	for (const enum AVPixelFormat *f = formats; *f != AV_PIX_FMT_NONE; f++)
		if (*f == AV_PIX_FMT_NVTEGRA)
			return *f;
	return formats[0];
}
#endif

static struct decoder *decoder_of(long handle)
{
	struct decoder *d = handle >= 0 && handle < MAX_DECODERS ? &decoders[handle] : NULL;

	return d && d->ctx && d->thread != LEAVING ? d : NULL;
}

/* Whether there is anything to gain: a host that would decode on the
 * processor like the guest is better left alone, unless told to (for trying
 * all this where there is no hardware). */
long gx_video_available(void)
{
#ifdef __SWITCH__
	return 1;
#else
	return getenv("GX_VIDEO") != NULL;
#endif
}

/* FFmpeg's decoder: the whole of it on the Switch and on a PC, on the
 * Switch 2 what the hardware does not take. */
static int open_ffmpeg(struct decoder *d)
{
#if defined(__SWITCH__) && !defined(__SWITCH2__)
	{
		AVBufferRef *device = NULL;

		if (av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_NVTEGRA, NULL, NULL, 0) >= 0) {
			d->ctx->hw_device_ctx = device;
			d->ctx->get_format = pick_format;
			d->hardware = 1;
		} else {
			host_log("gx: video: the hardware decoder cannot be had: on the processor\n");
		}
	}
#endif
	/* On the processor, a picture of 1080p took 26 to 30 ms on one core
	 * while a page's scripts ran beside it: a 30 frames a second video
	 * fell behind. Pictures decoded on several at once (a few pictures'
	 * delay, which the queue of waiting pictures takes up). Not with the
	 * hardware (the Switch 1's): it needs none, they are four threads of
	 * the 96 the process has, and its pictures went wrong with them (a
	 * crash in av_buffer_ref()). */
	if (!d->hardware && d->codec->id != AV_CODEC_ID_MPEG4) {   /* DivX's packed B-frames do not go with them */
		d->ctx->thread_count = FFMPEG_THREADS;
		d->ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
		d->ctx->thread_type = FF_THREAD_FRAME;
	}
	d->plain = av_frame_alloc();
	if (!d->plain || avcodec_open2(d->ctx, d->codec, NULL) < 0) {
		host_log("gx: video: the host's %s decoder does not open\n", d->codec->name);
		return -1;
	}
	host_log("gx: video: %s is decoded by the host%s\n", d->codec->name,
		 d->hardware ? ", in hardware" : " on the processor");
	return 0;
}

/* Takes out of the decoder what it has ready, so that it takes more in. */
static void collect(struct decoder *d)
{
	for (;;) {
		AVFrame *frame = av_frame_alloc();
		int full;

		host_lock_acquire(d->lock);
		full = d->count == MAX_WAITING;
		host_lock_release(d->lock);
		if (!frame || full || avcodec_receive_frame(d->ctx, frame) < 0) {
			av_frame_free(&frame);
			return;
		}
		host_lock_acquire(d->lock);
		d->waiting[(d->head + d->count++) % MAX_WAITING] = frame;
		if (frame->opaque)
			d->takes_ns += ((int64_t)(host_now_ns() - d->idle_ns - (uint64_t)frame->opaque) - d->takes_ns) / 4;
		host_lock_release(d->lock);
	}
}

/* What FFmpeg still holds, before another goes on or at the end. */
static void drain(struct decoder *d)
{
	avcodec_send_packet(d->ctx, NULL);
	collect(d);
}

/* A packet as the guest's player has it, or an empty one (size 0). */
static AVPacket *new_packet(const uint8_t *data, long size, int64_t pts)
{
	AVPacket *packet = av_packet_alloc();

	if (!packet || size <= 0)
		return packet;
	if (av_new_packet(packet, size) < 0) {
		av_packet_free(&packet);
		return NULL;
	}
	memcpy(packet->data, data, size);
	packet->pts = packet->dts = pts;
	return packet;
}

/* Gives FFmpeg a packet, which takes as long as the first of its threads that
 * is to be free again needs; an empty one at the end of the video. */
static int decode(struct decoder *d, const AVPacket *packet)
{
	uint64_t start = host_now_ns(), took;
	int ret;

	if (!packet->size) {
		if (!d->drained)
			drain(d);
		d->drained = 1;
		return 0;
	}
	d->drained = 0;
	ret = avcodec_send_packet(d->ctx, packet);
	if (ret == AVERROR(EAGAIN)) {
		collect(d);
		ret = avcodec_send_packet(d->ctx, packet);
	}
	collect(d);
	took = host_now_ns() - start;
	decode_ns += took;
	if (took > slowest_decode_ns)
		slowest_decode_ns = took;
	if (!d->hardware && (int64_t)d->ctx->width * d->ctx->height > 1920 * 1088)
		__atomic_store_n(&large_at, start, __ATOMIC_RELAXED);
	if (ret < 0)
		complain(ret == AVERROR(EAGAIN) ? "the decoder takes no more packets" : "a packet was refused", ret);
	return ret < 0 && ret != AVERROR(EAGAIN) ? -1 : 0;
}

/* ---------- FFmpeg's own thread ---------- */

/* With less than this to spare pictures are not smoothed. */
#define SMOOTHED_NS 150000000

/* Whether no other picture is made from the one in a packet. */
static int nothing_needs(const AVPacket *packet, enum AVCodecID codec)
{
	const uint8_t *data = packet->data;

	for (int i = 0; i + 3 < packet->size; i++) {
		if (data[i] || data[i + 1] || data[i + 2] != 1)
			continue;
		if (codec == AV_CODEC_ID_HEVC) {
			int type = data[i + 3] >> 1 & 63;

			if (type <= 34)                /* up to 31 a picture, then what pictures are read with */
				return type < 15 && type % 2 == 0;
		} else if (codec == AV_CODEC_ID_H264) {
			int type = data[i + 3] & 31;

			if (type <= 5 || type == 7 || type == 8)
				return type == 1 && !(data[i + 3] & 0x60);
		} else {
			return 0;
		}
	}
	return 0;
}

/* Leaves out what is seen least when pictures would come out too late. First
 * the smoothing at the edges of blocks, a sixth of the work: a second of a disc
 * copy without it is still 50 dB from what it should be. Then pictures no other
 * is made from, which the player would throw away with all the work in them.
 * (FFmpeg's own skip_frame gives such a picture one of the threads all the same,
 * and saves next to nothing.)
 * A film may be late from its first picture on, as when it is resumed at a
 * demanding place: by how much is not known then, until one is on time. (Late
 * pictures alone do not say so: ExoPlayer wants the first at once, and the time
 * of the next few can be just past while many are waiting here.)
 * 0: the packet is not to be decoded. */
static int keep_up(struct decoder *d, const AVPacket *packet)
{
	int64_t due = d->shown_ns + (packet->pts - d->shown_pts) * 1000;
	int64_t spare = d->shown ? due - (int64_t)host_now_ns() - d->takes_ns : d->late > 1 && d->count < PICTURES_AHEAD - 2 ? -1 : INT64_MAX;
	int smooth = spare >= SMOOTHED_NS;

	if (spare < 0 && nothing_needs(packet, d->ctx->codec_id)) {
		left_out++;
		return 0;
	}
	d->ctx->skip_loop_filter = smooth ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
	not_smooth += !smooth;
	return 1;
}

static void forget_pictures(struct decoder *d)
{
	while (d->count) {
		av_frame_free(&d->waiting[d->head]);
		d->head = (d->head + 1) % MAX_WAITING;
		d->count--;
	}
	av_frame_free(&d->current);
}

static void free_decoder(struct decoder *d)
{
	AVCodecContext *ctx = d->ctx;

	forget_pictures(d);
	av_frame_free(&d->plain);
	avcodec_free_context(&ctx);
	host_lock_acquire(lock);
	d->ctx = NULL;
	d->thread = NO_THREAD;
	live_decoders--;
	say_decoders("closed", d - decoders);
	host_cond_signal(freed);
	host_lock_release(lock);
}

static void work(void *arg)
{
	struct decoder *d = arg;

	host_lock_acquire(d->lock);
	while (d->thread == WORKING) {
		AVPacket *packet;
		int wanted;

		if (!d->packet_count || d->count >= PICTURES_AHEAD) {
			uint64_t since = host_now_ns();

			host_cond_wait(d->wanted, d->lock, -1);
			d->idle_ns += host_now_ns() - since;
			continue;
		}
		packet = d->packets[d->first_packet];
		d->first_packet = (d->first_packet + 1) % MAX_PACKETS;
		d->packet_count--;
		d->busy = 1;
		wanted = !packet->size || keep_up(d, packet);
		host_lock_release(d->lock);
		packet->opaque = (void *)(host_now_ns() - d->idle_ns);
		if (wanted)
			decode(d, packet);
		av_packet_free(&packet);
		host_lock_acquire(d->lock);
		d->busy = 0;
		host_cond_signal(d->done);
	}
	host_lock_release(d->lock);
	free_decoder(d);
	host_thread_exit();
}

/* Not with the hardware, which is quick and has a delay of its own. */
static int start_work(struct decoder *d)
{
	if (d->hardware)
		return 0;
	d->thread = WORKING;
	if (!host_thread_start(work, d))
		return 0;
	d->thread = NO_THREAD;
	return -1;
}

static long hand_over(struct decoder *d, const uint8_t *data, long size, int64_t pts)
{
	AVPacket *packet;
	int full;

	host_lock_acquire(d->lock);
	full = d->packet_count == MAX_PACKETS;
	host_lock_release(d->lock);
	if (full)                              /* nobody else adds to them */
		return 1;
	packet = new_packet(data, size, pts);
	if (!packet)
		return -1;
	host_lock_acquire(d->lock);
	d->packets[(d->first_packet + d->packet_count++) % MAX_PACKETS] = packet;
	host_cond_signal(d->wanted);
	host_lock_release(d->lock);
	return 2;
}

/* The next picture, for which the thread is given a moment. `more`: there is
 * none yet, but it needs no other packet for one. */
static AVFrame *next_picture(struct decoder *d, int *more)
{
	AVFrame *frame = NULL;

	host_lock_acquire(d->lock);
	if (!d->count && (d->packet_count || d->busy)) {
		not_ready += !d->waited;
		d->waited = 1;
		host_cond_wait(d->done, d->lock, PICTURE_WAIT_NS);
	}
	if (d->count) {
		frame = d->waiting[d->head];
		d->head = (d->head + 1) % MAX_WAITING;
		d->count--;
		d->waited = 0;
		host_cond_signal(d->wanted);
	}
	*more = !frame && (d->packet_count || d->busy);
	host_lock_release(d->lock);
	return frame;
}

static void forget_packets(struct decoder *d)
{
	for (; d->packet_count; d->packet_count--) {
		av_packet_free(&d->packets[d->first_packet]);
		d->first_packet = (d->first_packet + 1) % MAX_PACKETS;
	}
}

/* The thread is idle when this returns, and stays so until the next packet. */
static void stop_work(struct decoder *d)
{
	host_lock_acquire(d->lock);
	forget_packets(d);
	while (d->busy)
		host_cond_wait(d->done, d->lock, -1);
	d->waited = d->shown = d->late = 0;
	host_lock_release(d->lock);
}

static int one_leaves(void)
{
	for (int i = 0; i < MAX_DECODERS; i++)
		if (decoders[i].thread == LEAVING)
			return 1;
	return 0;
}

long gx_video_open(long codec, long width, long height, const uint8_t *extradata, long size)
{
	static const enum AVCodecID ids[GX_VIDEO_CODECS] = {
		[GX_VIDEO_H264] = AV_CODEC_ID_H264, [GX_VIDEO_VP9] = AV_CODEC_ID_VP9,
		[GX_VIDEO_AV1] = AV_CODEC_ID_AV1, [GX_VIDEO_VP8] = AV_CODEC_ID_VP8,
		[GX_VIDEO_HEVC] = AV_CODEC_ID_HEVC, [GX_VIDEO_MPEG4] = AV_CODEC_ID_MPEG4,
	};
	const AVCodec *found = codec >= 0 && codec < GX_VIDEO_CODECS ? avcodec_find_decoder(ids[codec]) : NULL;
	struct decoder *d = NULL;
	long handle = -1;

	host_lock_acquire(host_lock_once(&lock));
	if (!freed)
		freed = host_cond_new();
	while (one_leaves())                   /* the memory for a 4K film is not there twice */
		host_cond_wait(freed, lock, -1);
	host_cond_signal(freed);               /* it wakes one, and another may wait */
	for (int i = 0; i < MAX_DECODERS && !d; i++)
		if (!decoders[i].ctx) {
			d = &decoders[i];
			handle = i;
		}
	if (d && found) {
		*d = (struct decoder){
			.codec = found, .ctx = avcodec_alloc_context3(found),
			.lock = d->lock ? d->lock : host_lock_new(),
			.wanted = d->wanted ? d->wanted : host_cond_new(),
			.done = d->done ? d->done : host_cond_new(),
		};
		live_decoders += d->ctx != NULL;   /* until gx_video_close(), even if it fails below */
	}
	host_lock_release(lock);
	if (!d || !found || !d->ctx)
		return -1;
	if (size > 0) {
		d->ctx->extradata = av_mallocz(size + AV_INPUT_BUFFER_PADDING_SIZE);
		if (d->ctx->extradata) {
			memcpy(d->ctx->extradata, extradata, size);
			d->ctx->extradata_size = size;
		}
	}
	d->ctx->pkt_timebase = (AVRational){ 1, 1000000 };
#ifdef __SWITCH2__
	d->nx2 = nx2_video_open(codec, width, height, d->ctx);
	d->fresh = 1;
	if (!d->nx2)
#endif
	if (open_ffmpeg(d) || start_work(d)) {
		gx_video_close(handle);
		return -1;
	}
	say_decoders("opened", handle);
	return handle;
}

void gx_video_describe(long handle, const struct gx_colours *colours, long degrees)
{
	struct decoder *d = decoder_of(handle);

	if (!d)
		return;
	d->said = *colours;
	d->turned = degrees / 90 & 3;
}

#ifdef __SWITCH2__
/* The hardware does not decode this video after all: FFmpeg goes on with it,
 * from the next picture that needs no other. */
static int give_up_nx2(struct decoder *d)
{
	nx2_video_close(d->nx2);
	d->nx2 = NULL;
	host_log("gx: video: on the processor from here\n");
	return (avcodec_is_open(d->ctx) ? 0 : open_ffmpeg(d)) || start_work(d) ? -1 : 0;
}

/* Whether a packet of H.264 is an IDR picture; -1 if it has no picture. */
static int is_idr(const uint8_t *data, long size)
{
	for (long i = 0; i + 3 < size; i++) {
		int type;

		if (data[i] || data[i + 1] || data[i + 2] != 1)
			continue;
		type = data[i + 3] & 31;
		if (type >= 1 && type <= 5)
			return type == 5;
		i += 3;
	}
	return -1;
}

/* Before each packet: whether FFmpeg takes it, though there is the hardware. */
static int bridges(struct decoder *d, const uint8_t *data, long size)
{
	int idr = d->codec->id == AV_CODEC_ID_H264 && size > 0 ? is_idr(data, size) : -1;

	if (idr < 0)
		return d->bridging;
	if (d->fresh && !idr) {
		if (!avcodec_is_open(d->ctx) && open_ffmpeg(d))
			return 0;
		host_log("gx: video: it starts in the middle: on the processor until an IDR picture\n");
		d->bridging = 1;
		d->bridged = 0;
	}
	d->fresh = 0;
	if (d->bridging && idr) {
		host_log("gx: video: an IDR picture after %d others: in hardware from here\n", d->bridged);
		drain(d);
		avcodec_flush_buffers(d->ctx);
		d->bridging = 0;
	}
	d->bridged += d->bridging;
	return d->bridging;
}
#endif

/* A packet as the guest's player has it, or nothing (size 0) when there are
 * no more and what is left inside is wanted. */
long gx_video_send(long handle, const uint8_t *data, long size, int64_t pts)
{
	struct decoder *d = decoder_of(handle);
	AVPacket *packet;
	int ret;

	if (!d)
		return -1;
#ifdef __SWITCH2__
	if (d->nx2 && !bridges(d, data, size)) {
		ret = nx2_video_send(d->nx2, data, size, pts);
		if (ret != NX2_VIDEO_BROKEN)
			return ret == NX2_VIDEO_LATER;
		if (give_up_nx2(d))
			return -1;
	}
#endif
	if (d->thread)
		return hand_over(d, data, size, pts);
	packet = avcodec_is_open(d->ctx) ? new_packet(data, size, pts) : NULL;
	if (!packet)
		return -1;
	ret = decode(d, packet);
	av_packet_free(&packet);
	return ret;
}

/* What the stream does not say of its colours, or the hardware does not hand on. */
static void complete_colours(struct decoder *d, struct gx_video_frame *f)
{
	if (f->range == AVCOL_RANGE_UNSPECIFIED && d->said.full_range)
		f->range = AVCOL_RANGE_JPEG;
	if (f->space == AVCOL_SPC_RGB || f->space == AVCOL_SPC_UNSPECIFIED)
		f->space = d->said.space;
	if (!f->transfer || f->transfer == AVCOL_TRC_UNSPECIFIED)
		f->transfer = d->said.transfer;
	if (!f->primaries || f->primaries == AVCOL_PRI_UNSPECIFIED)
		f->primaries = d->said.primaries;
	d->colours = (struct gx_colours){ f->range == AVCOL_RANGE_JPEG, f->space, f->transfer, f->primaries };
}

long gx_video_receive(long handle, struct gx_video_frame *out)
{
	struct decoder *d = decoder_of(handle);
	AVFrame *frame;
	int more;

	if (!d)
		return -1;
#ifdef __SWITCH2__
	if (d->nx2 && !d->bridging && !d->count) {
		int ret = nx2_video_receive(d->nx2, out);

		if (ret == NX2_VIDEO_DONE) {
			av_frame_free(&d->current);
			complete_colours(d, out);
		}
		if (ret == NX2_VIDEO_DONE && !d->pictures++)
			host_log("gx: video: first picture, %dx%d\n", out->width, out->height);
		if (ret != NX2_VIDEO_BROKEN)
			return ret == NX2_VIDEO_LATER ? 2 : ret;
		return give_up_nx2(d) ? -1 : 0;
	}
#endif
	frame = next_picture(d, &more);
	if (!frame)
		return more ? 2 : 0;
	av_frame_free(&d->current);
	d->current = frame;
	out->width = frame->width;
	out->height = frame->height;
	/* An AVI file's times are in the order of decoding: the best of both, new_packet() gives them as such too. */
	out->pts = frame->pts != AV_NOPTS_VALUE && d->codec->id != AV_CODEC_ID_MPEG4 ? frame->pts : frame->best_effort_timestamp;
#if LIBAVUTIL_VERSION_MAJOR >= 58
	out->key = !!(frame->flags & AV_FRAME_FLAG_KEY);
#else
	out->key = frame->key_frame;
#endif
	out->range = frame->color_range;
	out->primaries = frame->color_primaries;
	out->transfer = frame->color_trc;
	out->space = frame->colorspace;
	complete_colours(d, out);
	if (!d->pictures++)
		host_log("gx: video: first picture, %dx%d (%s)\n", frame->width, frame->height,
			 av_get_pix_fmt_name(frame->format));
	return 1;
}

/* The picture last received, where the processor can read it. */
static const AVFrame *plain_picture(struct decoder *d)
{
	int ret;

	if (!d || !d->current || !d->current->hw_frames_ctx)
		return d ? d->current : NULL;
	/* Out of the decoder's memory first. */
	av_frame_unref(d->plain);
	ret = av_hwframe_transfer_data(d->plain, d->current, 0);
	if (ret < 0) {
		complain("a picture could not be taken out of the decoder", ret);
		return NULL;
	}
	return d->plain;
}

static void count_copy(uint64_t start)
{
	uint64_t took = host_now_ns() - start;

	copy_ns += took;
	if (took > slowest_copy_ns)
		slowest_copy_ns = took;
	copied++;
}

/* The planes of the picture last received, and how many bits it has. */
static int decoded_picture(struct decoder *d, struct gx_picture *out, int *bits)
{
	const AVPixFmtDescriptor *kind;
	const AVFrame *frame;

	*bits = 8;
#ifdef __SWITCH2__
	if (d && d->nx2 && !d->current) {
		if (nx2_video_picture(d->nx2, out))
			return -1;
		out->colours = d->colours;
		return 0;
	}
#endif
	frame = plain_picture(d);
	if (!frame)
		return -1;
	kind = av_pix_fmt_desc_get(frame->format);
	if (kind->nb_components < 3 || kind->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_HWACCEL)) {
		complain("a picture is of a kind that is not handled", AVERROR(ENOSYS));
		return -1;
	}
	*bits = kind->comp[0].depth;
	*out = (struct gx_picture){
		.y = frame->data[0],
		.u = frame->data[1],
		.v = frame->format == AV_PIX_FMT_NV12 ? frame->data[1] + 1 : frame->data[2],
		.y_stride = frame->linesize[0],
		.uv_stride = frame->linesize[1] << (1 - kind->log2_chroma_h),
		.uv_step = frame->format == AV_PIX_FMT_NV12 ? 2 : 1 << (1 - kind->log2_chroma_w),
		.width = frame->width,
		.height = frame->height,
		.colours = d->colours,
	};
	return 0;
}

/* Dolby Vision's profile 5, told from the others as FFmpeg does it: those have
 * pictures in ordinary colours too, which are shown as if there was no more. */
static int dolby_vision(const AVFrame *frame, struct dovi *out)
{
	/* The eye's three colours, as light, in BT.2020's red, green and blue. */
	static const double from_eye[3][3] = {
		{ 3.06441879, -2.16597676, 0.10155818 },
		{ -0.65612108, 1.78554118, -0.12943749 },
		{ 0.01736321, -0.04725154, 1.03004253 },
	};
	const AVFrameSideData *side = frame ? av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_METADATA) : NULL;
	const AVDOVIRpuDataHeader *header;
	const AVDOVIDataMapping *mapping;
	const AVDOVIColorMetadata *colours;
	double one, top;

	if (!side)
		return 0;
	header = av_dovi_get_header((const AVDOVIMetadata *)side->data);
	mapping = av_dovi_get_mapping((const AVDOVIMetadata *)side->data);
	colours = av_dovi_get_color((const AVDOVIMetadata *)side->data);
	if (header->vdr_rpu_profile || !header->bl_video_full_range_flag)
		return 0;

	*out = (struct dovi){ 0 };
	one = 1.0 / (1LL << header->coef_log2_denom);
	top = (1 << header->bl_bit_depth) - 1;
	for (int c = 0; c < 3; c++) {
		const AVDOVIReshapingCurve *curve = &mapping->curves[c];

		for (int i = 0; i < AV_DOVI_MAX_PIECES; i++) {
			float *bend = out->bends[c][i];

			bend[0] = i < curve->num_pivots - 1 ? curve->pivots[i] / top : 2;
			for (int k = 0; k <= curve->poly_order[i] && k < 3; k++)
				bend[1 + k] = curve->poly_coef[i][k] * one;
		}
		if (curve->mapping_idc[0] != AV_DOVI_MAPPING_MMR)
			continue;
		if (curve->num_pivots > 2)
			complain("a Dolby Vision picture mixes its colours in several ways, the first is taken for all", AVERROR(ENOSYS));
		out->mixed[c] = 1;
		out->mixes[c][0][0] = curve->mmr_constant[0] * one;
		for (int order = 0; order < curve->mmr_order[0]; order++) {
			for (int k = 0; k < 7; k++)
				out->mixes[c][2 * order + (k > 2)][k > 2 ? k - 3 : k + 1] = curve->mmr_coef[0][order][k] * one;
		}
	}
	for (int row = 0; row < 3; row++) {
		out->offset[row] = av_q2d(colours->ycc_to_rgb_offset[row]);
		for (int column = 0; column < 3; column++) {
			out->to_eye[3 * column + row] = av_q2d(colours->ycc_to_rgb_matrix[3 * row + column]);
			for (int k = 0; k < 3; k++)
				out->to_bt2020[3 * column + row] += from_eye[row][k] * av_q2d(colours->rgb_to_lms_matrix[3 * k + column]);
		}
	}
	return 1;
}

long gx_video_show(long handle, long on_time)
{
	uint64_t start = host_now_ns();
	struct decoder *d = decoder_of(handle);
	struct gx_picture picture;
	struct dovi dovi;
	int bits;
	long ret;

	if (decoded_picture(d, &picture, &bits))
		return -1;
	if (on_time && d->thread == WORKING) {
		host_lock_acquire(d->lock);
		if (on_time > 0) {
			d->shown = 1;
			d->shown_ns = start;
			d->shown_pts = d->current->pts;
		} else {
			d->late++;
		}
		host_lock_release(d->lock);
	}
	ret = picture_show(&picture, bits, dolby_vision(d->current, &dovi) ? &dovi : NULL, d->turned);
	count_copy(start);
	return ret;
}

/* The picture last received, into three planes of the guest's: Y, U and V,
 * the last two at half the size each way. */
long gx_video_copy(long handle, uint8_t *y, long y_stride, uint8_t *u, long u_stride,
		   uint8_t *v, long v_stride)
{
	uint64_t start = host_now_ns();
	struct gx_picture picture;
	int bits;

	if (decoded_picture(decoder_of(handle), &picture, &bits))
		return -1;
	for (int row = 0; row < picture.height; row++)
		picture_row(y + row * y_stride, picture.y + (size_t)row * picture.y_stride, picture.width, 1, bits, row);
	for (int row = 0; row < (picture.height + 1) / 2; row++) {
		size_t at = (size_t)row * picture.uv_stride;

		picture_row(u + row * u_stride, picture.u + at, (picture.width + 1) / 2, picture.uv_step, bits, row);
		picture_row(v + row * v_stride, picture.v + at, (picture.width + 1) / 2, picture.uv_step, bits, row);
	}
	count_copy(start);
	return 0;
}

void gx_video_flush(long handle)
{
	struct decoder *d = decoder_of(handle);

	if (!d)
		return;
	if (d->thread)
		stop_work(d);
#ifdef __SWITCH2__
	if (d->nx2) {
		nx2_video_flush(d->nx2);
		d->fresh = 1;
		d->bridging = 0;
	}
	if (avcodec_is_open(d->ctx))
#endif
	avcodec_flush_buffers(d->ctx);
	forget_pictures(d);
	d->drained = 0;
}

void gx_video_close(long handle)
{
	struct decoder *d = decoder_of(handle);

	if (!d)
		return;
#ifdef __SWITCH2__
	if (d->nx2)
		nx2_video_close(d->nx2);
#endif
	if (!d->thread) {
		free_decoder(d);
		return;
	}
	/* FFmpeg first ends the pictures it has begun, in 4K a quarter of a
	 * second. The app's main thread waits for this function, so the
	 * decoder's own thread does that. */
	host_lock_acquire(lock);
	host_lock_acquire(d->lock);
	forget_packets(d);
	d->thread = LEAVING;
	host_cond_signal(d->wanted);
	host_lock_release(d->lock);
	host_lock_release(lock);
}

void *video_symbol(const char *name)
{
	static const struct {
		const char *name;
		void *fn;
	} ours[] = {
		{ "gx_video_available", gx_video_available }, { "gx_video_open", gx_video_open },
		{ "gx_video_describe", gx_video_describe },
		{ "gx_video_send", gx_video_send },           { "gx_video_receive", gx_video_receive },
		{ "gx_video_copy", gx_video_copy },           { "gx_video_flush", gx_video_flush },
		{ "gx_video_show", gx_video_show },
		{ "gx_video_close", gx_video_close },
	};

	for (size_t i = 0; i < sizeof(ours) / sizeof(ours[0]); i++)
		if (!strcmp(name, ours[i].name))
			return ours[i].fn;
	return NULL;
}
