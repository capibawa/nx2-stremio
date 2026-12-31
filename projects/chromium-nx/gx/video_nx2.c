/*
 * video_nx2 - the Switch 2's own video decoder, through libounce.
 *
 * It takes VP8 up to 1080p, and H.264, VP9 and AV1 up to 4K, the last two also
 * with 10 bits; HEVC it does not offer. It works on its own:
 * pictures come some time after their packets, in the order they are shown, and
 * it takes no packets while all its images are full.
 */
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavutil/pixdesc.h>
#include <switch.h>
#include <switch2/video/decoder.h>
#include "gx.h"
#include "rgb10.h"
#include "video_nx2.h"
#ifdef __SWITCH__
#include "nx/nx.h"
#endif

#define MAX_PACKETS 32
#define MAX_TIMES 64
/* The most packets that wait here: more only when one sample is several. */
#define ENOUGH_PACKETS 2
#define PICTURE_WAIT_NS 10000000ULL
/* No picture for so long, though it has packets enough for one: it stalls. */
#define STALL_NS 1500000000ULL
#define STALL_PACKETS 12
#define MAX_ERRORS 8

/* A fault in here ends the program without a word. One that ended before the
 * hardware gave this many pictures leaves it alone at its next start. */
#define TRIAL_PICTURES 48
#define TRIAL_NAME "hardware-video"
static enum { TRIAL_TO_COME, TRIAL_ON, TRIAL_PASSED, TRIAL_FAILED } trial;
static int trial_pictures;

static void end_trial(void)
{
	if (trial == TRIAL_ON) {
		host_trial_end(TRIAL_NAME);
		trial = TRIAL_PASSED;
	}
}

/* Pictures of 10 bits are whole only as RGB (rgb10.c): as Y, U and V they are
 * written over each other, as if they had 8. This is BT.2020 in the full
 * range, in which no other film's colours are cut off. */
#define TEN_BITS_POLICY 6
static __thread int ten_bits;   /* while such a decoder is opened */

#ifdef __SWITCH__   /* not in test/decoder, whose decoder is a stand-in without these functions */
/* Which step of videoDecoderCreate() failed (build-nx.sh: --wrap). */
#define STEP(name, declared, passed) \
	Result __real_##name declared; \
	Result __wrap_##name declared \
	{ \
		Result rc = __real_##name passed; \
		if (R_FAILED(rc)) \
			host_log("gx: video: %s: %#x\n", #name, rc); \
		return rc; \
	}
STEP(gsvOpenSync, (GsvSync *s), (s))
STEP(viddecInitialize, (void), ())
STEP(viddecImagePoolCreate, (ViddecImagePool *out, const GsvDecodeImagePreference *preference, u32 count, void *backing, u64 size),
     (out, preference, count, backing, size))
STEP(viddecOpenDecoder, (ViddecDecoder *d), (d))
STEP(viddecDecoderRegisterImage, (ViddecDecoder *d, u32 slot, u32 image), (d, slot, image))
STEP(gsvSyncCreateEvent, (GsvSync *s, u32 slot, Event *event, bool autoclear), (s, slot, event, autoclear))
STEP(viddecDecoderStart, (ViddecDecoder *d), (d))

/* libounce knows only pictures of 8 bits: the kind of image, and how much
 * memory the decoder works in. */
Result __real_viddecMakeImagePreference(GsvDecodeImagePreference *out, u32 width, u32 height, u32 format, ViddecTilingMode tiling);
Result __wrap_viddecMakeImagePreference(GsvDecodeImagePreference *out, u32 width, u32 height, u32 format, ViddecTilingMode tiling)
{
	return __real_viddecMakeImagePreference(out, width, height, ten_bits ? ViddecOutputFormat_RgbaHdr : format, tiling);
}

/* videoDecoderCreate() wants tiles of Y, U and V, by the image's type. */
#define TILES_OF_RGB10A2 0xf
Result __real_gsvGetCpuImageDescriptor(u32 image, GsvCpuImageDescriptor *out);
Result __wrap_gsvGetCpuImageDescriptor(u32 image, GsvCpuImageDescriptor *out)
{
	Result rc = __real_gsvGetCpuImageDescriptor(image, out);

	if (ten_bits && R_SUCCEEDED(rc) && out->type == TILES_OF_RGB10A2)
		out->type = GsvCpuImageType_Nv12BlockLinear;
	return rc;
}

static VideoDecoder *lent_to;                  /* the one that has nx_video_memory */

/* From a closed decoder, once the service has let go of it. */
static void take_back(VideoDecoder *whole)
{
	MemoryInfo info;
	u32 page;

	if (__atomic_load_n(&lent_to, __ATOMIC_ACQUIRE) != whole)
		return;
	for (int ms = 0; ms < 2000; ms++) {
		if (R_SUCCEEDED(svcQueryMemory(&info, &page, (u64)nx_video_memory)) && (info.perm & Perm_Rw) == Perm_Rw) {
			__atomic_store_n(&lent_to, NULL, __ATOMIC_RELEASE);
			return;
		}
		svcSleepThread(1000000);
	}
	host_log("gx: video: the service keeps the decoder's memory\n");
}

Result __real_viddecDecoderInitialize(ViddecDecoder *d, const ViddecDecoderConfig *config, void *work, u64 work_size,
				      const void *codec_config, size_t size);
Result __wrap_viddecDecoderInitialize(ViddecDecoder *d, const ViddecDecoderConfig *config, void *work, u64 work_size,
				      const void *codec_config, size_t size)
{
	VideoDecoder *whole = (VideoDecoder *)((char *)d - offsetof(VideoDecoder, decoder));
	ViddecDecoderConfig ours = *config;
	VideoDecoder *nobody = NULL;
	Result rc = 0;

	/* libounce's sizes were too small in 4K and for 10 bits: 0xfa66f in place
	 * of the first picture, and with twice as much all came. Smaller films
	 * have hardly more room for each picture they refer to. */
	free(work);
	whole->work_size = work_size *= 2;
	whole->work = NULL;                    /* libounce would free ours */
	if (nx_video_memory && work_size <= NX_VIDEO_MEMORY &&
	    __atomic_compare_exchange_n(&lent_to, &nobody, whole, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
		work = nx_video_memory;
	else
		whole->work = work = aligned_alloc(0x1000, work_size);
	if (work)
		armDCacheFlush(work, work_size);
	else
		rc = MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
	if (ten_bits)
		ours.output_format = ViddecOutputFormat_RgbaHdr;
	if (R_SUCCEEDED(rc))
		rc = __real_viddecDecoderInitialize(d, &ours, work, work_size, codec_config, size);
	if (R_FAILED(rc))
		host_log("gx: video: viddecDecoderInitialize: %#x with %lu MB\n", rc, work_size >> 20);
	return rc;
}

/* The service hands out the event of a slot once (0x200f3 the second time),
 * and libounce gives a closed decoder's slot to the next one, which then has
 * to ask for its pictures over and over. There are 63: none is used again. */
void __wrap_gsvSyncFreeSlot(GsvSync *s, u32 slot)
{
	gsvSyncDisarmEvent(s, slot);
}
#else
static void take_back(VideoDecoder *whole) {}
#endif

struct nx2_video {
	VideoDecoder decoder;
	VideoDecoderConfig config;
	int bits;                          /* 0: not known yet */
	int open;
	int fed;                           /* it has had a packet */
	AVCodecContext *ctx;               /* the video's, not ours */
	AVBSFContext *split;               /* VP9: several pictures in one packet */
	/* Not taken by the decoder yet. The last one is kept until another
	 * follows: the decoder wants to be told with the last of a video that
	 * it is. */
	AVPacket *packets[MAX_PACKETS];
	int count;
	int draining;
	/* The times of the pictures it owes: what comes with another is from
	 * before a flush. */
	int64_t times[MAX_TIMES];
	int owed;
	uint64_t alive;                    /* when it last gave a picture, or owed none */
	int errors;
	VideoFrame frame;                  /* the picture last received */
	uint8_t *linear;                   /* a copy in rows, of images in tiles */
	size_t linear_size;
};

/* How many bits a video of AV1 or VP9 has, which its first packet says for
 * sure; 0 if it is not known or no video of 4:2:0. AV1's colours too, for
 * those that the container does not name. */
static int bits_of(struct nx2_video *v, const uint8_t *data, long size)
{
	const AVPixFmtDescriptor *kind;
	AVCodecParserContext *parser;
	uint8_t *packet;
	int length;

	if (v->config.codec == ViddecCodec_Vp9) {
		if (size > 0 && (data[0] & 0xf0) == 0x80)   /* profile 0 */
			return 8;
		/* Profile 2, a whole picture: whether it has 12. */
		return size > 4 && (data[0] & 0xfc) == 0x90 && !(data[4] & 0x80) ? 10 : 0;
	}
	parser = av_parser_init(AV_CODEC_ID_AV1);
	if (!parser)
		return 0;
	av_parser_parse2(parser, v->ctx, &packet, &length, data, size, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
	kind = av_pix_fmt_desc_get(parser->format);
	av_parser_close(parser);
	return kind && v->ctx->profile == AV_PROFILE_AV1_MAIN ? kind->comp[0].depth : 0;
}

/* H.264 says it in its parameters, as a file or a stream has them: High 10,
 * High 4:2:2, High 4:4:4 and CAVLC 4:4:4 are not for the hardware. */
static int is_beyond_high(const uint8_t *data, long size)
{
	int profile = 0;

	if (size > 1 && data[0] == 1)
		profile = data[1];
	for (long i = 0; !profile && i + 4 < size; i++)
		if (!data[i] && !data[i + 1] && data[i + 2] == 1 && (data[i + 3] & 31) == 7)
			profile = data[i + 4];
	return profile == 110 || profile == 122 || profile == 244 || profile == 44;
}

static void forget_packets(struct nx2_video *v)
{
	while (v->count)
		av_packet_free(&v->packets[--v->count]);
	v->draining = 0;
	v->owed = 0;
	v->alive = host_now_ns();
}

static void release_frame(struct nx2_video *v)
{
	if (v->frame.width)
		videoDecoderReleaseFrame(&v->decoder, &v->frame);
}

/* Opens the decoder for pictures with so many bits. */
static int start(struct nx2_video *v, int bits)
{
	Result rc;

	ten_bits = bits > 8;
	if (ten_bits) {
		v->config.color_policy = TEN_BITS_POLICY;
		v->config.tiling = ViddecTilingMode_BlockLinear;
	}
	rc = videoDecoderCreate(&v->decoder, &v->config);
	ten_bits = 0;
	if (R_FAILED(rc)) {
		take_back(&v->decoder);
		host_log("gx: video: the hardware decoder refuses %ux%u with %d bits (%#x)\n", v->config.width, v->config.height, bits, rc);
		end_trial();
		return -1;
	}
	host_log("gx: video: %ux%u of %s with %d bits is decoded in hardware\n", v->config.width, v->config.height,
		 avcodec_get_name(v->ctx->codec_id), bits);
	v->bits = bits;
	v->open = 1;
	v->alive = host_now_ns();
	return 0;
}

static void stop(struct nx2_video *v)
{
	release_frame(v);
	forget_packets(v);
	if (v->open) {
		videoDecoderClose(&v->decoder);
		take_back(&v->decoder);
	}
	v->open = v->fed = 0;
}

struct nx2_video *nx2_video_open(int codec, int width, int height, AVCodecContext *ctx)
{
	static const struct {
		ViddecCodec codec;
		int whole_blocks, max_width, max_height;
	} known[GX_VIDEO_CODECS] = {           /* HEVC: nothing is small enough */
		[GX_VIDEO_H264] = { ViddecCodec_H264, 1, 3840, 2176 },
		[GX_VIDEO_VP9] = { ViddecCodec_Vp9, 0, 3840, 2176 },
		[GX_VIDEO_AV1] = { ViddecCodec_Av1, 0, 3840, 2176 },
		[GX_VIDEO_VP8] = { ViddecCodec_Vp8, 0, 1920, 1088 },
	};
	struct nx2_video *v;

	if (codec == GX_VIDEO_H264 && is_beyond_high(ctx->extradata, ctx->extradata_size)) {
		host_log("gx: video: H.264 with more than 8 bits or with more colour is not for the hardware decoder\n");
		return NULL;
	}
	if (width <= 0 || height <= 0 || width > known[codec].max_width || height > known[codec].max_height) {
		host_log("gx: video: %dx%d is not for the hardware decoder\n", width, height);
		return NULL;
	}
	if (trial == TRIAL_TO_COME)
		trial = host_trial_begin(TRIAL_NAME) ? TRIAL_ON : TRIAL_FAILED;
	if (trial == TRIAL_FAILED)
		return NULL;
	v = calloc(1, sizeof(*v));
	if (!v)
		return NULL;
	if (codec == GX_VIDEO_VP9 &&
	    (av_bsf_alloc(av_bsf_get_by_name("vp9_superframe_split"), &v->split) < 0 ||
	     (v->split->par_in->codec_id = AV_CODEC_ID_VP9, av_bsf_init(v->split) < 0))) {
		av_bsf_free(&v->split);
		free(v);
		return NULL;
	}
	/* H.264 codes 1080 rows as 1088, and the decoder makes its images as
	 * large as it is told: with 1080 it stalls on B-frames.
	 * The largest packet is left to libounce: its sizes for the decoder's
	 * working memory were measured with that. */
	v->ctx = ctx;
	v->config.codec = known[codec].codec;
	v->config.width = known[codec].whole_blocks ? (width + 15) & ~15 : width;
	v->config.height = known[codec].whole_blocks ? (height + 15) & ~15 : height;
	if (codec == GX_VIDEO_H264) {
		v->config.codec_config = ctx->extradata;
		v->config.codec_config_size = ctx->extradata_size;
	}
	/* The others with their first packet, when it is known what they are. */
	if (codec != GX_VIDEO_AV1 && codec != GX_VIDEO_VP9 && start(v, 8)) {
		free(v);
		return NULL;
	}
	return v;
}

/* Remembers that a picture is to come; twice the same time is one picture. */
static void owe(struct nx2_video *v, int64_t pts)
{
	for (int i = 0; i < v->owed; i++)
		if (v->times[i] == pts)
			return;
	if (!v->owed)
		v->alive = host_now_ns();
	if (v->owed < MAX_TIMES)
		v->times[v->owed++] = pts;
}

/* Whether a picture of this time was owed. One a second before it was lost. */
static int settle(struct nx2_video *v, int64_t pts)
{
	int found = 0, left = 0;

	for (int i = 0; i < v->owed; i++)
		found |= v->times[i] == pts;
	if (!found)
		return 0;
	for (int i = 0; i < v->owed; i++)
		if (v->times[i] != pts && v->times[i] > pts - 1000000)
			v->times[left++] = v->times[i];
	v->owed = left;
	return 1;
}

/* Gives the decoder what it takes now. */
static int submit(struct nx2_video *v)
{
	while (v->count > (v->draining ? 0 : 1)) {
		AVPacket *packet = v->packets[0];
		Result rc = videoDecoderSubmit(&v->decoder, packet->data, packet->size, packet->pts * 1000,
					       v->draining && v->count == 1, 0);

		if (rc == KERNELRESULT(TimedOut))
			return NX2_VIDEO_LATER;
		if (R_FAILED(rc)) {
			host_log("gx: video: the hardware decoder refuses a packet (%#x)\n", rc);
			return NX2_VIDEO_BROKEN;
		}
		v->fed = 1;
		owe(v, packet->pts);
		av_packet_free(&packet);
		memmove(v->packets, v->packets + 1, --v->count * sizeof(v->packets[0]));
	}
	return NX2_VIDEO_DONE;
}

/* Puts a packet in the queue, or the pictures it is made of. */
static int queue(struct nx2_video *v, AVPacket *packet)
{
	if (!v->split) {
		v->packets[v->count++] = packet;
		return 0;
	}
	if (av_bsf_send_packet(v->split, packet) < 0) {
		av_packet_free(&packet);
		return -1;
	}
	while (packet && v->count < MAX_PACKETS && av_bsf_receive_packet(v->split, packet) >= 0) {
		v->packets[v->count++] = packet;
		packet = av_packet_alloc();
	}
	av_packet_free(&packet);
	return 0;
}

int nx2_video_send(struct nx2_video *v, const uint8_t *data, long size, int64_t pts)
{
	AVPacket *packet;
	int ret = submit(v);

	if (ret == NX2_VIDEO_BROKEN || v->count > ENOUGH_PACKETS)
		return ret;
	if (size <= 0) {
		v->draining = 1;
		return submit(v);
	}
	if (!v->bits) {
		int bits = bits_of(v, data, size);

		if (bits != 8 && bits != 10) {
			host_log("gx: video: neither 8 nor 10 bits, or not 4:2:0: not for the hardware decoder\n");
			return NX2_VIDEO_BROKEN;
		}
		v->bits = bits;
	}
	if (!v->open && start(v, v->bits))
		return NX2_VIDEO_BROKEN;
	packet = av_packet_alloc();
	if (!packet || av_new_packet(packet, size) < 0) {
		av_packet_free(&packet);
		return NX2_VIDEO_BROKEN;
	}
	memcpy(packet->data, data, size);
	packet->pts = pts;
	if (queue(v, packet))
		host_log("gx: video: a VP9 packet that is not understood is left out\n");
	return submit(v) == NX2_VIDEO_BROKEN ? NX2_VIDEO_BROKEN : NX2_VIDEO_DONE;
}

int nx2_video_receive(struct nx2_video *v, struct gx_video_frame *out)
{
	release_frame(v);
	if (submit(v) == NX2_VIDEO_BROKEN)
		return NX2_VIDEO_BROKEN;
	while (v->owed || v->count > 1) {
		Result rc = videoDecoderGetFrame(&v->decoder, &v->frame, PICTURE_WAIT_NS);

		if (R_SUCCEEDED(rc)) {
			v->alive = host_now_ns();
			v->errors = 0;
			if (++trial_pictures == TRIAL_PICTURES)
				end_trial();
			if (!settle(v, v->frame.timestamp_ns / 1000)) {
				release_frame(v);
				continue;
			}
			if (v->bits > 8) {   /* scaled to its image, if it is smaller */
				v->frame.width = v->config.width;
				v->frame.height = v->config.height;
			}
			*out = (struct gx_video_frame){
				.width = v->frame.width,
				.height = v->frame.height,
				.pts = v->frame.timestamp_ns / 1000,
				.range = v->ctx->color_range,
				.primaries = v->ctx->color_primaries,
				.transfer = v->ctx->color_trc,
				.space = v->ctx->colorspace,
			};
			return NX2_VIDEO_DONE;
		}
		if (rc != KERNELRESULT(TimedOut)) {
			host_log("gx: video: the hardware decoder gives an error for a picture (%#x)\n", rc);
			if (++v->errors >= MAX_ERRORS)
				return NX2_VIDEO_BROKEN;
			continue;
		}
		if (host_now_ns() - v->alive < STALL_NS)
			return NX2_VIDEO_LATER;
		/* It may only want more packets, unless it takes none. */
		if (v->owed + v->count < STALL_PACKETS && v->count <= ENOUGH_PACKETS && !v->draining)
			return NX2_VIDEO_LATER;
		if (v->draining && !v->count) {
			/* The end, but for pictures that will never come. */
			host_log("gx: video: %d pictures were not decoded\n", v->owed);
			v->owed = 0;
			break;
		}
		host_log("gx: video: the hardware decoder has stalled, with %d packets\n", v->owed + v->count);
		return NX2_VIDEO_BROKEN;
	}
	return NX2_VIDEO_NONE;
}

int nx2_video_picture(struct nx2_video *v, struct gx_picture *out)
{
	const VideoFrame *f = &v->frame;
	const VideoDecoderImage *image = &v->decoder.images[f->slot];
	size_t row = (f->width + 15) & ~15, luma = row * ((f->height + 1) & ~1), size = luma * 3 / 2;
	const uint8_t *y = f->planes[0], *uv = f->planes[1];
	Result rc;

	if (!f->width)
		return -1;
	if (!y) {
		/* In the graphics chip's tiles, not in rows. */
		if (v->linear_size < size) {
			free(v->linear);
			v->linear = malloc(size);
			v->linear_size = v->linear ? size : 0;
			if (!v->linear)
				return -1;
		}
		if (v->bits > 8) {
			armDCacheFlush(image->backing, image->backing_size);
			rgb10_planes(image->backing, image->descriptor.planes[0].block[0], f->width, f->height, v->linear,
				     v->linear + luma, row);
		} else if (R_FAILED(rc = videoDecoderCopyFrame(&v->decoder, f, v->linear, row, v->linear + luma, row))) {
			host_log("gx: video: a picture cannot be copied (%#x)\n", rc);
			return -1;
		}
		y = v->linear;
		uv = v->linear + luma;
	}
	*out = (struct gx_picture){
		.y = y,
		.u = uv,
		.v = uv + 1,
		.y_stride = f->planes[0] ? f->pitches[0] : row,
		.uv_stride = f->planes[0] ? f->pitches[1] : row,
		.uv_step = 2,
		.width = f->width,
		.height = f->height,
	};
	return 0;
}

/* Not videoDecoderFlush(): it forgets the image that videoDecoderGetFrame()
 * waits for without giving it back, so the decoder has one less after a jump, and
 * none after a few. It is opened anew with the next packet. */
void nx2_video_flush(struct nx2_video *v)
{
	uint64_t begun = host_now_ns();

	if (v->split)
		av_bsf_flush(v->split);
	if (!v->fed) {
		forget_packets(v);
		return;
	}
	host_log("gx: video: a jump: the hardware decoder begins anew\n");
	stop(v);
	host_log("gx: video: it was closed within %lu ms\n", (unsigned long)((host_now_ns() - begun) / 1000000));
}

void nx2_video_close(struct nx2_video *v)
{
	stop(v);
	av_bsf_free(&v->split);
	free(v->linear);
	free(v);
	end_trial();
}
