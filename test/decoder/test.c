/*
 * video.c and video_nx2.c on a PC, with a stand-in for the console's decoder:
 * FFmpeg behind libounce's interface, that decodes some time after it is given
 * packets, has four images, and takes nothing while they are full. Plays a file
 * as the layer's MediaCodec does and counts the pictures.
 * As the console's, it passes over all H.264 before an IDR picture (tests 23
 * and 31: 54 and 57 packets of a video resumed in the middle).
 *   test FILE [seek|stall|refuse|middle|again MS|player MS [BEHIND]|vlc MS BEFORE]
 * middle: from the second whole picture on, and from it again after 100.
 * again: closed after 20 pictures, while each packet takes FFmpeg MS ms, and opened again.
 * player: a picture every MS ms, all of FFmpeg's threads together, a sixth less
 * without smoothing. They are shown when they are due and thrown away 30 ms
 * later, but for one every 100 ms, as ExoPlayer does. It pauses for a second in
 * the middle, or starts BEHIND ms late.
 * vlc: as player, but the film was jumped to BEFORE ms after its beginning: it throws away what is before that, and its time begins with the first
 * picture after it. It does not say when a picture is due, only shows it then.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <switch2/video/decoder.h>
#define picture_show shown_on_the_screen
#include "picture.c"
#undef picture_show
#include "gx.h"
#include "video.h"

#define IMAGES 4
static const char *mode = "";
struct fake { AVCodecContext *ctx; AVPacket *in[8]; bool last; int packets, held; AVFrame *ready[IMAGES], *out[IMAGES]; int count; uint64_t due; long given; bool h264, begun, rgb; long passed; };

uint64_t host_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ULL + t.tv_nsec; }
uint8_t *picture_room(struct room **room, size_t size) { return (uint8_t *)(*room = realloc(*room, size)); }
void host_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
void host_log_commit(void) {}
int host_trial_begin(const char *name) { return !getenv("TRIAL_FAILED"); }
void host_trial_end(const char *name) { printf("the trial is over\n"); }
struct host_lock { pthread_mutex_t m; };
struct host_cond { pthread_cond_t c; };
struct host_lock *host_lock_new(void) { struct host_lock *l = malloc(sizeof(*l)); pthread_mutex_init(&l->m, NULL); return l; }
void host_lock_acquire(struct host_lock *l) { pthread_mutex_lock(&l->m); }
void host_lock_release(struct host_lock *l) { pthread_mutex_unlock(&l->m); }
struct host_cond *host_cond_new(void) { struct host_cond *c = malloc(sizeof(*c)); pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&c->c, &a); return c; }
int host_cond_wait(struct host_cond *c, struct host_lock *l, int64_t ns)
{
	uint64_t until = host_now_ns() + ns;

	if (ns < 0) return pthread_cond_wait(&c->c, &l->m) != 0;
	return pthread_cond_timedwait(&c->c, &l->m, &(struct timespec){ until / 1000000000, until % 1000000000 }) != 0;
}
void host_cond_signal(struct host_cond *c) { pthread_cond_signal(&c->c); }
struct start { void (*fn)(void *); void *arg; };
static void *start(void *p) { struct start s = *(struct start *)p; free(p); s.fn(s.arg); return NULL; }
int host_thread_start(void (*fn)(void *), void *arg) { struct start *s = malloc(sizeof(*s)); pthread_t t; *s = (struct start){ fn, arg }; if (pthread_create(&t, NULL, start, s)) return -1; pthread_detach(t); return 0; }
void host_thread_exit(void) { pthread_exit(NULL); }
/* video.c's avcodec_send_packet(). */
static long taken, unsmoothed, slow_ms, behind_ms;
int slow_send_packet(AVCodecContext *ctx, const AVPacket *p)
{
	static long sent;
	int ret;

	unsmoothed += ctx->skip_loop_filter == AVDISCARD_ALL;
	if (slow_ms && p) {
		enum { THREADS = 8 };
		static uint64_t done[THREADS];
		uint64_t now = host_now_ns(), first;

		done[sent++ % THREADS] = now + THREADS * slow_ms * (ctx->skip_loop_filter == AVDISCARD_ALL ? 833333 : 1000000);
		first = done[sent % THREADS];
		if (first > now) nanosleep(&(struct timespec){ (first - now) / 1000000000, (first - now) % 1000000000 }, NULL);
	}
	ret = avcodec_send_packet(ctx, p);
	taken += p && !ret;
	return ret;
}
static long shown, bright, uncopied, numbers;
static uint8_t *copy; /* I420, of the picture shown next */
static bool same_as_copy(const struct gx_picture *p, int bits)
{
	int cw = p->width / 2, ch = p->height / 2;
	const uint8_t *u = copy + p->width * p->height, *v = u + cw * ch;
	uint8_t row[8192];

	for (int y = 0; y < p->height; y++) { picture_row(row, p->y + y * p->y_stride, p->width, 1, bits, y); if (memcmp(copy + y * p->width, row, p->width)) return false; }
	for (int y = 0; y < ch; y++) {
		picture_row(row, p->u + y * p->uv_stride, cw, p->uv_step, bits, y); if (memcmp(u + y * cw, row, cw)) return false;
		picture_row(row, p->v + y * p->uv_stride, cw, p->uv_step, bits, y); if (memcmp(v + y * cw, row, cw)) return false;
	}
	return true;
}
/* A Dolby Vision video of profile 5: its first picture's record (DOVI=FILE). */
static void say_dovi(const struct dovi *d)
{
	const char *name = getenv("DOVI");
	FILE *f = name ? fopen(name, "wb") : NULL;

	for (int c = 0; c < 3; c++) printf("dovi: %c is %g + %g v + %g v^2 from %g, then from %g; mixed %g, offset %g\n", "YUV"[c], d->bends[c][0][1], d->bends[c][0][2], d->bends[c][0][3], d->bends[c][0][0], d->bends[c][1][0], d->mixed[c], d->offset[c]);
	for (int r = 0; r < 3; r++) printf("dovi: %8.4f %8.4f %8.4f   %8.4f %8.4f %8.4f\n", d->to_eye[r], d->to_eye[r + 3], d->to_eye[r + 6], d->to_bt2020[r], d->to_bt2020[r + 3], d->to_bt2020[r + 6]);
	if (f) { fwrite(d, sizeof(*d), 1, f); fclose(f); }
}
long picture_show(const struct gx_picture *p, int bits, const struct dovi *dovi, int turned) { if (!shown) printf("shown as range %d, space %d, transfer %d, primaries %d, %d quarter turns\n", p->colours.full_range, p->colours.space, p->colours.transfer, p->colours.primaries, turned); if (dovi && !shown) say_dovi(dovi); shown++; if (!strcmp(mode, "player") || !strcmp(mode, "vlc")) return 0; uncopied += !same_as_copy(p, bits); bright += copy[p->width * (p->height / 2) + p->width / 2]; return 0; }

static int open_now;
Result videoDecoderCreate(VideoDecoder *d, const VideoDecoderConfig *c)
{
	static const int ids[] = { [ViddecCodec_H264] = AV_CODEC_ID_H264, [ViddecCodec_Vp9] = AV_CODEC_ID_VP9, [ViddecCodec_Av1] = AV_CODEC_ID_AV1, [ViddecCodec_Vp8] = AV_CODEC_ID_VP8 };
	struct fake *f = calloc(1, sizeof(*f));
	const AVCodec *codec = avcodec_find_decoder(ids[c->codec]);

	if (!strcmp(mode, "refuse")) { free(f); return 0xfa66f; }
	if (open_now++) { printf("fake: two at once\n"); exit(1); }
	printf("fake: codec %d, %ux%u, config %zu\n", c->codec, c->width, c->height, c->codec_config_size);
	f->ctx = avcodec_alloc_context3(codec);
	if (c->codec_config_size) { f->ctx->extradata = av_mallocz(c->codec_config_size + 64); memcpy(f->ctx->extradata, c->codec_config, c->codec_config_size); f->ctx->extradata_size = c->codec_config_size; }
	avcodec_open2(f->ctx, codec, NULL);
	f->h264 = c->codec == ViddecCodec_H264;
	f->rgb = c->color_policy == 6 && c->tiling == ViddecTilingMode_BlockLinear;
	d->fake = f;
	return 0;
}
static void work(struct fake *f)
{
	while (f->count + f->held < IMAGES && host_now_ns() > f->due) {
		AVFrame *frame = av_frame_alloc();
		int ret;

		if (!strcmp(mode, "stall") && f->given > 40) { av_frame_free(&frame); return; }
		ret = avcodec_receive_frame(f->ctx, frame);
		if (!ret) { f->ready[f->count++] = frame; f->due = host_now_ns() + 4000000; continue; }
		av_frame_free(&frame);
		if (f->packets) {
			avcodec_send_packet(f->ctx, f->in[0]);
			av_packet_free(&f->in[0]);
			memmove(f->in, f->in + 1, --f->packets * sizeof(f->in[0]));
			f->due = host_now_ns() + 1000000;
		} else if (f->last) { avcodec_send_packet(f->ctx, NULL); f->last = false; }
		else return;
	}
}
Result videoDecoderSubmit(VideoDecoder *d, const void *s, size_t n, s64 t, bool end, u64 timeout)
{
	struct fake *f = d->fake;

	work(f);
	if (f->packets == 3 || f->count + f->held == IMAGES) return KERNELRESULT(TimedOut);
	if (f->h264 && !f->begun) {
		const uint8_t *b = s;

		for (size_t i = 0; i + 3 < n && !f->begun; i++) f->begun = !b[i] && !b[i + 1] && b[i + 2] == 1 && (b[i + 3] & 31) == 5;
		if (!f->begun) { f->passed++; return 0; }
	}
	f->in[f->packets] = av_packet_alloc(); av_new_packet(f->in[f->packets], n); memcpy(f->in[f->packets]->data, s, n); f->in[f->packets++]->pts = t;
	f->last = end;
	return 0;
}
/* U or V for a dot, as the console makes it: a quarter from the neighbour in the row, and in each second row half from the one below. */
static double colour_of(const AVFrame *a, int plane, int x, int y)
{
	int w = a->width / 2, h = a->height / 2, near = av_clip(x / 2 + (x & 1 ? 1 : -1), 0, w - 1), below = FFMIN(y / 2 + (y & 1), h - 1);
	const uint16_t *here = (uint16_t *)(a->data[plane] + y / 2 * a->linesize[plane]), *next = (uint16_t *)(a->data[plane] + below * a->linesize[plane]);

	return (3 * here[x / 2] + here[near] + 3 * next[x / 2] + next[near]) / 8. - 512;
}
/* As the console gives pictures of 10 bits (a test there, 2026-12-27). The last one is kept, to compare it. Colours that no screen has, black with much red, are cut off: not compared. */
static AVFrame *whole;
static uint8_t *cut; /* for each two by two dots */
static u32 rounded(double v, uint8_t *cut) { *cut |= v < 0 || v > 1023; return v < 0 ? 0 : v > 1023 ? 1023 : (u32)(v + 0.5); }
static void write_rgb(VideoDecoderImage *image, const AVFrame *a)
{
	int across = (a->width + 15) / 16;

	free(image->backing);
	image->backing_size = (size_t)across * ((a->height + 127) / 128) * 8192; image->backing = calloc(1, image->backing_size);
	image->descriptor.planes[0].block[0] = across;
	free(cut); cut = calloc(a->width / 2, a->height / 2);
	for (int y = 0; y < a->height; y++) for (int x = 0; x < a->width; x++) {
		double l = ((uint16_t *)(a->data[0] + y * a->linesize[0]))[x], u = colour_of(a, 1, x, y), v = colour_of(a, 2, x, y);
		size_t b = x * 4, at = (y / 128 * across + b / 64) * 8192 + y % 128 / 8 * 512 + ((b & 32) << 3) + ((y & 4) << 5) + ((b & 16) << 2) + ((y & 3) << 4) + (b & 15);

		uint8_t *c = &cut[y / 2 * (a->width / 2) + x / 2];

		*(u32 *)((char *)image->backing + at) = rounded(l + 1.4746 * v, c) | rounded(l - 0.16455 * u - 0.57135 * v, c) << 10 | rounded(l + 1.8814 * u, c) << 20 | 3u << 30;
	}
	av_frame_free(&whole); whole = av_frame_clone(a);
}
/* The numbers of a copy that are not what FFmpeg's picture has with 8 bits; -1 if one is further from it than 1. U and V are a little softer than there. */
static long inexact(const uint8_t *copy)
{
	const uint8_t *at = copy; uint8_t row[8192]; uint16_t soft[8192]; long n = 0;

	for (int p = 0; p < 3; p++) for (int y = 0, w = whole->width >> !!p; y < whole->height >> !!p; y++, at += w) {
		const uint16_t *from = (uint16_t *)(whole->data[p] + y * whole->linesize[p]);

		for (int x = 0; x < w; x++) soft[x] = p ? (from[FFMAX(x - 1, 0)] + 6 * from[x] + from[FFMIN(x + 1, w - 1)] + 4) / 8 : from[x];
		picture_row(row, (uint8_t *)soft, w, 1, 10, y);
		for (int x = 0; x < w; x++) { if (cut[(p ? y : y / 2) * (whole->width / 2) + (p ? x : x / 2)]) continue; if (abs(row[x] - at[x]) > 1) return -1; n += row[x] != at[x]; }
	}
	return n;
}
Result videoDecoderGetFrame(VideoDecoder *d, VideoFrame *o, u64 timeout)
{
	struct fake *f = d->fake;
	uint64_t until = host_now_ns() + timeout;

	memset(o, 0, sizeof(*o));
	while (work(f), !f->count) { if (host_now_ns() >= until) return KERNELRESULT(TimedOut); nanosleep(&(struct timespec){ 0, 200000 }, NULL); }
	for (o->slot = 0; f->out[o->slot]; o->slot++) ;
	f->out[o->slot] = f->ready[0]; memmove(f->ready, f->ready + 1, --f->count * sizeof(f->ready[0]));
	f->held++; f->given++;
	o->width = f->out[o->slot]->width; o->height = f->out[o->slot]->height; o->timestamp_ns = f->out[o->slot]->pts;
	if (f->rgb) write_rgb(&d->images[o->slot], f->out[o->slot]);
	return 0;
}
Result videoDecoderCopyFrame(VideoDecoder *d, const VideoFrame *f, u8 *y, size_t yp, u8 *uv, size_t uvp)
{
	AVFrame *a = ((struct fake *)d->fake)->out[f->slot];
	for (u32 r = 0; r < f->height; r++) memcpy(y + r * yp, a->data[0] + r * a->linesize[0], f->width);
	for (u32 r = 0; r < f->height / 2; r++) for (u32 x = 0; x < f->width / 2; x++) { uv[r * uvp + 2 * x] = a->data[1][r * a->linesize[1] + x]; uv[r * uvp + 2 * x + 1] = a->data[2][r * a->linesize[2] + x]; }
	return 0;
}
void videoDecoderReleaseFrame(VideoDecoder *d, VideoFrame *f) { struct fake *k = d->fake; av_frame_free(&k->out[f->slot]); k->held--; memset(f, 0, sizeof(*f)); }
/* It loses an image: see nx2_video_flush(). */
Result videoDecoderFlush(VideoDecoder *d) { printf("fake: flushed\n"); exit(1); }
void videoDecoderClose(VideoDecoder *d) { struct fake *f = d->fake; open_now--; while (f->packets) av_packet_free(&f->in[--f->packets]); while (f->count) av_frame_free(&f->ready[--f->count]); if (f->held) printf("fake: %d images not given back\n", f->held); if (f->passed) printf("fake: %ld packets passed over\n", f->passed); avcodec_free_context(&f->ctx); free(f); av_frame_free(&whole); free(cut); cut = NULL; for (int i = 0; i < IMAGES; i++) free(d->images[i].backing); memset(d, 0, sizeof(*d)); }

int main(int argc, char **argv)
{
	AVFormatContext *file = NULL; AVPacket *p = av_packet_alloc(); AVBSFContext *annexb = NULL; AVStream *st;
	int codec, ahead = 0, more = 0, draining = 0, ended = 0, v, disorder = 0, wrong = 0, seeks = 0; long refused = 0, packets = 0, h, spins = 0, got = 0, gaps = 0; int64_t last = INT64_MIN, last_shown = INT64_MIN, first = 0;
	bool have = false; size_t room = 0; int64_t clock = 0, longest = 0, shown_ns = 0, begun_ns = 0, caught_up_ns = 0; long dropped = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);

	if (argc > 2) mode = argv[2];
	if (argc > 3) slow_ms = atol(argv[3]);
	if (argc > 4) behind_ms = atol(argv[4]);
	bool vlc = !strcmp(mode, "vlc"), plays = vlc || !strcmp(mode, "player"); int64_t opened_ns = host_now_ns();
	avformat_open_input(&file, argv[1], NULL, NULL); avformat_find_stream_info(file, NULL);
	v = av_find_best_stream(file, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0); st = file->streams[v];
	codec = st->codecpar->codec_id == AV_CODEC_ID_H264 ? GX_VIDEO_H264 : st->codecpar->codec_id == AV_CODEC_ID_VP9 ? GX_VIDEO_VP9 : st->codecpar->codec_id == AV_CODEC_ID_HEVC ? GX_VIDEO_HEVC : GX_VIDEO_AV1;
	if (codec == GX_VIDEO_H264 || codec == GX_VIDEO_HEVC) { av_bsf_alloc(av_bsf_get_by_name(codec == GX_VIDEO_H264 ? "h264_mp4toannexb" : "hevc_mp4toannexb"), &annexb); avcodec_parameters_copy(annexb->par_in, st->codecpar); av_bsf_init(annexb); }
	AVCodecParameters *par = annexb ? annexb->par_out : st->codecpar;
	h = gx_video_open(codec, par->width, par->height, par->extradata, par->extradata_size);
	gx_video_describe(h, &(struct gx_colours){ 1, GX_BT2020, GX_PQ, GX_BT2020 }, 270); /* only for what the stream itself does not say */
	int64_t from = 0;
	if (!strcmp(mode, "middle")) {
		for (int keys = 0; keys < 2;) { av_packet_unref(p); if (av_read_frame(file, p) < 0) return 1; if (p->stream_index == v && p->flags & AV_PKT_FLAG_KEY) { keys++; from = p->pts; } }
		av_packet_unref(p); av_seek_frame(file, v, from, AVSEEK_FLAG_BACKWARD);
	}
	/* The layer's MediaCodec.Worker.step(). */
	while (!ended) {
		struct gx_video_frame f;

		if (!have && !draining) {
			while ((have = av_read_frame(file, p) >= 0) && p->stream_index != v) av_packet_unref(p);
			if (have && annexb) { av_bsf_send_packet(annexb, p); av_bsf_receive_packet(annexb, p); }
		}
		if (have && ahead < 4) {
			int ret = gx_video_send(h, p->data, p->size, av_rescale_q(p->pts, st->time_base, (AVRational){ 1, 1000000 }));

			more = 1;
			if (ret == 1) { ahead = 4; refused++; continue; }
			packets++; ahead += ret != 2; have = false; av_packet_unref(p);
		} else if (!have && !draining && ahead < 4) {
			draining = gx_video_send(h, NULL, 0, 0) != 1;
			more = 1; ahead = draining ? ahead : 4;
		} else if (more || draining) {
			int ret = gx_video_receive(h, &f);

			more = ret > 0; ahead = ret && ahead ? ahead - 1 : 0;
			if (ret == 1) {
				got++; disorder += f.pts <= last; last = f.pts; wrong += f.width != par->width || f.height != par->height;
				if ((size_t)f.width * f.height * 3 / 2 > room) copy = realloc(copy, room = (size_t)f.width * f.height * 3 / 2);
				if (!plays && gx_video_copy(h, copy, f.width, copy + f.width * f.height, f.width / 2, copy + f.width * f.height * 5 / 4, f.width / 2)) uncopied++;
				if (whole) { long n = inexact(copy); numbers += n; uncopied += n < 0 || n > f.width * f.height / 150; }
				if (!first) first = f.pts;
				long on_time = 0;
				if (plays) {
					int64_t early;

					if (vlc && f.pts < first + behind_ms * 1000) { gx_video_drop(h); continue; }
					if (vlc && !clock) { begun_ns = host_now_ns(); clock = begun_ns - f.pts * 1000; printf("the first after %lld ms\n", (long long)(begun_ns - opened_ns) / 1000000); }
					if (!clock) { begun_ns = host_now_ns(); clock = begun_ns - f.pts * 1000 - behind_ms * 1000000; }
					if (got == 60 && !behind_ms) { sleep(1); clock += 1000000000; }
					early = f.pts * 1000 + clock - host_now_ns();
					if (early < (vlc ? -21000000 : -30000000) && host_now_ns() - shown_ns < 100000000) { dropped++; if (vlc) gx_video_drop(h); continue; }
					shown_ns = host_now_ns();
					on_time = vlc || early > 0 ? 1 : -1;
					if (early > 0 && !caught_up_ns) caught_up_ns = shown_ns;
					if (early > 0) nanosleep(&(struct timespec){ 0, early }, NULL);
				}
				gx_video_show(h, on_time);
				if (last_shown != INT64_MIN) { gaps += f.pts - last_shown > 60000; if (f.pts - last_shown > longest) longest = f.pts - last_shown; }
				last_shown = f.pts;
				if ((!strcmp(mode, "seek") || !strcmp(mode, "middle")) && got == 100 && !seeks++) {
					printf("seek at %.2f s\n", f.pts / 1e6); av_packet_unref(p); have = false; ahead = more = draining = 0; last = INT64_MIN;
					gx_video_flush(h); gx_video_flush(h); av_seek_frame(file, v, from, AVSEEK_FLAG_BACKWARD); last_shown = INT64_MIN;
				}
				if (!strcmp(mode, "again") && got == 20) {
					int64_t closes = host_now_ns(), closed;

					gx_video_close(h); closed = host_now_ns();
					if (gx_video_receive(h, &f) != -1) wrong++;
					h = gx_video_open(codec, par->width, par->height, par->extradata, par->extradata_size);
					slow_ms = 0;
					printf("closed after %lld ms, opened %lld ms later\n", (long long)(closed - closes) / 1000000, (long long)(host_now_ns() - closed) / 1000000);
					av_packet_unref(p); have = false; ahead = more = draining = 0; last = last_shown = INT64_MIN; av_seek_frame(file, v, 0, AVSEEK_FLAG_BACKWARD);
				}
			} else if (!ret && draining) ended = 1;
			else spins++;
		} else { printf("nothing to do\n"); return 1; }
	}
	printf("first at %.2f s, %ld gaps; %ld packets, %ld pictures, %ld shown, %d out of order, %d of another size than the file says, last %.2f s, %ld waits, %ld refused, %ld copied wrong, brightness %ld; packets without smoothing: %ld, not given to FFmpeg: %ld\n", first / 1e6, gaps, packets, got, shown, disorder, wrong, last / 1e6, spins, refused, uncopied, bright / shown, unsmoothed, packets - taken);
	if (whole) printf("from RGB: %ld numbers are 1 off\n", numbers);
	if (plays) printf("%ld thrown away by the player, %lld ms at most from one shown to the next, on time after %lld ms\n", dropped, (long long)longest / 1000,
		caught_up_ns ? (long long)(caught_up_ns - begun_ns) / 1000000 : -1LL);
	video_report(); gx_video_close(h); free(copy);
	av_packet_free(&p); av_bsf_free(&annexb); avformat_close_input(&file);
	return 0;
}
