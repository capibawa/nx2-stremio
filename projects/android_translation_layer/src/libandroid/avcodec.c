/*
 * Stremio's FFmpeg decoder for ExoPlayer (NextLib) gives libavcodec a packet
 * and then takes one picture. With several threads more than one picture can
 * be waiting; libavcodec then refuses the next packet until one is taken, and
 * NextLib drops that packet. Every picture up to the next key frame is broken
 * or missing then. So a packet refused is kept here and given again.
 *
 * It is also where the colours of a video are known: neither NextLib nor MPV
 * hand them on with their pictures, and HDR shown as plain video is pale.
 *
 * ExoPlayer gives NextLib the HEVC videos whose profile it has no number for
 * (format range extensions), without asking MediaCodec. A film of 4K then came
 * at 8 pictures a second: that libavcodec has no fast code for 10 bits, and
 * NextLib turns each picture into RGB on one processor. So the host decodes
 * HEVC here too, and pictures with planes go to the screen as they are.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <glib.h>
#include <gxhost.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "native_window.h"
#include "original.h"

/* The first fields of the app's FFmpeg, which is checked to be this one */
enum { LIBAVUTIL = 61 };
typedef struct {
	const char *name;
} AVCodec;
typedef struct {
	void *av_class;
	int log_level_offset, codec_type;
	const AVCodec *codec;
	int codec_id;
	unsigned int codec_tag;
	void *priv_data, *internal, *opaque;
	int64_t bit_rate;
	int flags, flags2;
	uint8_t *extradata;
	int extradata_size;
} AVCodecContext;
typedef struct {
	void *buf;
	int64_t pts, dts;
	uint8_t *data;
	int size;
} AVPacket;
typedef struct {
	void *buffer;
	uint8_t *data;
	size_t size;
} AVBufferRef;
typedef struct {
	uint8_t *data[8];
	int linesize[8];
	uint8_t **extended_data;
	int width, height, nb_samples, format, pict_type, sample_aspect_ratio[2];
	int64_t pts, pkt_dts;
	int time_base[2], quality;
	void *opaque;
	int repeat_pict, sample_rate;
	AVBufferRef *buf[8];
} AVFrame;
enum { AV_PIX_FMT_YUV420P = 0, AV_PIX_FMT_YUVJ420P = 12 };
enum { AVERROR_INVALIDDATA = -0x41444e49 };

int bionic_dladdr(const void *address, Dl_info *info);

static struct original_library avcodec = { "libavcodec.so", "avcodec_version" };
#define REAL(function, type, ...) ((type (*)(__VA_ARGS__))original(&avcodec, #function))

static struct original_library avutil = { "libavutil.so", "av_opt_get_int" };

static GMutex lock;
static GHashTable *refused; // AVCodecContext: GQueue of AVPacket, for each that ever had one

static bool from_nextlib(const void *caller)
{
	Dl_info info;

	return bionic_dladdr(caller, &info) && info.dli_fname && strstr(info.dli_fname, "libmedia3ext");
}

/* A video of NextLib's that the host decodes. */
struct hosted {
	long decoder;
	int inside;             // packets whose pictures did not come out yet
	void *pool;             // AVBufferPool
	size_t pool_size;
};
static GHashTable *hosted; // AVCodecContext: struct hosted

static struct hosted *hosted_of(AVCodecContext *ctx)
{
	struct hosted *video;

	g_mutex_lock(&lock);
	video = hosted ? g_hash_table_lookup(hosted, ctx) : NULL;
	g_mutex_unlock(&lock);
	return video;
}

int bionic_avcodec_open2(AVCodecContext *ctx, const AVCodec *codec, void **options)
{
	struct hosted *video;
	long decoder;

	if (!codec || strcmp(codec->name, "hevc") || !from_nextlib(__builtin_return_address(0)))
		return REAL(avcodec_open2, int, AVCodecContext *, const AVCodec *, void **)(ctx, codec, options);
	if (((unsigned int (*)(void))original(&avutil, "avutil_version"))() >> 16 != LIBAVUTIL) {
		fprintf(stderr, "the app has another FFmpeg than the layer knows: it decodes this HEVC video itself, which is slow\n");
		return REAL(avcodec_open2, int, AVCodecContext *, const AVCodec *, void **)(ctx, codec, options);
	}
	decoder = gx_video_open(GX_VIDEO_HEVC, 0, 0, ctx->extradata, ctx->extradata_size);
	if (decoder < 0)
		return -EINVAL; // the host's log says why
	video = g_new0(struct hosted, 1);
	video->decoder = decoder;
	g_mutex_lock(&lock);
	if (!hosted)
		hosted = g_hash_table_new(NULL, NULL);
	g_hash_table_insert(hosted, ctx, video);
	g_mutex_unlock(&lock);
	return 0;
}

static int send_to_host(struct hosted *video, const AVPacket *packet)
{
	long result = gx_video_send(video->decoder, packet->data, packet->size, packet->pts);

	if (result == 1)
		return -EAGAIN;
	if (result < 0)
		return AVERROR_INVALIDDATA;
	video->inside++;
	return 0;
}

static int receive_from_host(struct hosted *video, AVFrame *frame)
{
	enum { AHEAD = 16 }; // as many as the host's threads and the order of the pictures need, and some
	struct gx_video_frame picture;
	int stride, rows;
	size_t size;
	long result;

	((void (*)(AVFrame *))original(&avutil, "av_frame_unref"))(frame);
	do {
		result = gx_video_receive(video->decoder, &picture);
	} while (result == 2 && video->inside > AHEAD);
	if (result != 1)
		return result < 0 ? AVERROR_INVALIDDATA : -EAGAIN;
	video->inside = MAX(video->inside - 1, 0);
	stride = (picture.width + 63) & ~63;
	rows = (picture.height + 1) & ~1;
	size = (size_t)stride * rows * 3 / 2;
	if (size != video->pool_size) {
		if (video->pool)
			((void (*)(void **))original(&avutil, "av_buffer_pool_uninit"))(&video->pool);
		video->pool = ((void *(*)(size_t, void *))original(&avutil, "av_buffer_pool_init"))(size, NULL);
		video->pool_size = video->pool ? size : 0;
	}
	frame->buf[0] = video->pool ? ((AVBufferRef *(*)(void *))original(&avutil, "av_buffer_pool_get"))(video->pool) : NULL;
	if (!frame->buf[0])
		return -ENOMEM;
	frame->data[0] = frame->buf[0]->data;
	frame->data[1] = frame->data[0] + (size_t)stride * rows;
	frame->data[2] = frame->data[1] + (size_t)stride / 2 * (rows / 2);
	frame->linesize[0] = stride;
	frame->linesize[1] = frame->linesize[2] = stride / 2;
	frame->extended_data = frame->data;
	frame->width = picture.width;
	frame->height = picture.height;
	frame->format = AV_PIX_FMT_YUV420P;
	frame->pts = picture.pts;
	if (gx_video_copy(video->decoder, frame->data[0], stride, frame->data[1], stride / 2, frame->data[2], stride / 2))
		return AVERROR_INVALIDDATA;
	set_video_colours(picture.range == 2, picture.space, picture.transfer, picture.primaries);
	return 0;
}

static void close_hosted(AVCodecContext *ctx)
{
	struct hosted *video = NULL;

	g_mutex_lock(&lock);
	if (hosted)
		g_hash_table_steal_extended(hosted, ctx, NULL, (gpointer *)&video);
	g_mutex_unlock(&lock);
	if (!video)
		return;
	gx_video_close(video->decoder);
	if (video->pool)
		((void (*)(void **))original(&avutil, "av_buffer_pool_uninit"))(&video->pool);
	g_free(video);
}

/* To libavcodec, or to the host's. */
static int send_packet(AVCodecContext *ctx, const AVPacket *packet)
{
	struct hosted *video = hosted_of(ctx);

	return video ? send_to_host(video, packet) : REAL(avcodec_send_packet, int, AVCodecContext *, const AVPacket *)(ctx, packet);
}

static GQueue *packets_of(AVCodecContext *ctx)
{
	GQueue *packets;

	g_mutex_lock(&lock);
	packets = refused ? g_hash_table_lookup(refused, ctx) : NULL;
	g_mutex_unlock(&lock);
	return packets;
}

static void forget_packets(AVCodecContext *ctx)
{
	GQueue *packets = NULL;
	AVPacket *packet;

	g_mutex_lock(&lock);
	if (refused)
		g_hash_table_steal_extended(refused, ctx, NULL, (gpointer *)&packets);
	g_mutex_unlock(&lock);
	if (!packets)
		return;
	while ((packet = g_queue_pop_head(packets)))
		REAL(av_packet_free, void, AVPacket **)(&packet);
	g_queue_free(packets);
}

/* Gives the packets kept, as far as they are taken now. */
static bool send_kept(AVCodecContext *ctx, GQueue *packets)
{
	bool sent = false;

	while (!g_queue_is_empty(packets)) {
		AVPacket *packet = g_queue_peek_head(packets);

		if (send_packet(ctx, packet) == -EAGAIN)
			break;
		g_queue_pop_head(packets);
		REAL(av_packet_free, void, AVPacket **)(&packet);
		sent = true;
	}
	return sent;
}

int bionic_avcodec_send_packet(AVCodecContext *ctx, const AVPacket *packet)
{
	GQueue *packets = packets_of(ctx);
	AVPacket *copy;
	int result = -EAGAIN;

	if (packets)
		send_kept(ctx, packets);
	if (!packets || g_queue_is_empty(packets))
		result = send_packet(ctx, packet);
	if (result != -EAGAIN || !from_nextlib(__builtin_return_address(0)))
		return result;
	copy = REAL(av_packet_clone, AVPacket *, const AVPacket *)(packet);
	if (!copy)
		return -ENOMEM;
	if (!packets) {
		fprintf(stderr, "libavcodec refused a packet of NextLib's; such packets are kept and given again\n");
		packets = g_queue_new();
		g_mutex_lock(&lock);
		if (!refused)
			refused = g_hash_table_new(NULL, NULL);
		g_hash_table_insert(refused, ctx, packets);
		g_mutex_unlock(&lock);
	}
	g_queue_push_tail(packets, copy);
	return 0;
}

static int option(AVCodecContext *ctx, const char *name)
{
	static int (*get)(void *, const char *, int, int64_t *);
	int64_t value = 0;

	if (!g_atomic_pointer_get(&get))
		g_atomic_pointer_set(&get, original(&avutil, "av_opt_get_int"));
	if (get(ctx, name, 0, &value) < 0)
		g_error("libavcodec has no option %s", name);
	return value;
}

static bool is_video(AVCodecContext *ctx)
{
	return !option(ctx, "ar"); // sound has a sample rate
}

int bionic_avcodec_receive_frame(AVCodecContext *ctx, AVFrame *frame)
{
	int (*receive)(AVCodecContext *, AVFrame *) = REAL(avcodec_receive_frame, int, AVCodecContext *, AVFrame *);
	GQueue *packets = packets_of(ctx);
	struct hosted *video = hosted_of(ctx);
	int result = video ? receive_from_host(video, frame) : receive(ctx, frame);

	if (packets && send_kept(ctx, packets) && result == -EAGAIN)
		result = video ? receive_from_host(video, frame) : receive(ctx, frame);
	if (!result && !video && is_video(ctx))
		set_video_colours(option(ctx, "color_range") == 2, option(ctx, "colorspace"), option(ctx, "color_trc"), option(ctx, "color_primaries"));
	return result;
}

void bionic_avcodec_flush_buffers(AVCodecContext *ctx)
{
	struct hosted *video = hosted_of(ctx);

	forget_packets(ctx);
	if (video) {
		gx_video_flush(video->decoder);
		video->inside = 0;
		return;
	}
	REAL(avcodec_flush_buffers, void, AVCodecContext *)(ctx);
}

void bionic_avcodec_free_context(AVCodecContext **ctx)
{
	if (ctx && *ctx) {
		forget_packets(*ctx);
		close_hosted(*ctx);
		if (is_video(*ctx))
			set_video_colours(0, 0, 0, 0);
	}
	REAL(avcodec_free_context, void, AVCodecContext **)(ctx);
}

/* NextLib turns each picture into RGB for its window, which is made of planes
 * again to be shown: those it has already go there as they are. */
int bionic_sws_scale(void *ctx, const uint8_t *const from[], const int from_stride[], int y, int rows, uint8_t *const to[], const int to_stride[])
{
	static struct original_library swscale = { "libswscale.so", "swscale_version" };
	static int (*get)(void *, const char *, int, int64_t *);
	int64_t format = -1, width = 0;

	if (from_nextlib(__builtin_return_address(0))) {
		if (!g_atomic_pointer_get(&get))
			g_atomic_pointer_set(&get, original(&avutil, "av_opt_get_int"));
		if (get(ctx, "src_format", 0, &format) < 0 || get(ctx, "srcw", 0, &width) < 0)
			g_error("libswscale has no such options");
	}
	if (format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P) {
		struct gx_picture planes = {
			.y = from[0], .u = from[1], .v = from[2], .y_stride = from_stride[0], .uv_stride = from_stride[1], .uv_step = 1,
			.width = width, .height = rows,
		};

		if (from_stride[1] == from_stride[2] && !y && window_shows_planes(to[0], &planes))
			return rows;
	}
	return ((int (*)(void *, const uint8_t *const *, const int *, int, int, uint8_t *const *, const int *))original(&swscale, "sws_scale"))(ctx, from, from_stride, y, rows, to, to_stride);
}
