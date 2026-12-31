#include <gxhost.h>

#include "../defines.h"
#include "../util.h"

#include "../../libandroid/native_window.h"
#include "../widgets/android_view_SurfaceView.h"

#include "../generated_headers/android_media_MediaCodec.h"

JNIEXPORT jboolean JNICALL Java_android_media_MediaCodec_native_1available(JNIEnv *env, jclass class)
{
	return gx_video_available() != 0;
}

/* range, standard and transfer: as MediaFormat has them, 0 where the container does not say */
JNIEXPORT jlong JNICALL Java_android_media_MediaCodec_native_1open(JNIEnv *env, jclass class, jint codec, jint width, jint height, jobject csd, jint range, jint standard, jint transfer, jint degrees)
{
	static const uint8_t spaces[] = {[1] = GX_BT709, [2] = GX_BT601, [4] = GX_BT601 + 1, [6] = GX_BT2020};
	static const uint8_t transfers[] = {[3] = GX_BT709, [6] = GX_PQ, [7] = GX_HLG};
	jlong decoder = gx_video_open(codec, width, height, (*env)->GetDirectBufferAddress(env, csd), (*env)->GetDirectBufferCapacity(env, csd));
	struct gx_colours colours = {.full_range = range == 1};

	if ((unsigned)standard < sizeof(spaces))
		colours.space = colours.primaries = spaces[standard];
	if ((unsigned)transfer < sizeof(transfers))
		colours.transfer = transfers[transfer];
	gx_video_describe(decoder, &colours, degrees);
	return decoder;
}

JNIEXPORT jint JNICALL Java_android_media_MediaCodec_native_1send(JNIEnv *env, jclass class, jlong decoder, jobject data, jint size, jlong time)
{
	// what the host cannot decode (-1) it says in its log; the pictures that follow may be fine
	return gx_video_send(decoder, data ? (*env)->GetDirectBufferAddress(env, data) : NULL, size, time);
}

/* A picture's colours, from FFmpeg's numbers to MediaFormat's: 0 where the video does not say */
static int color_range(const struct gx_video_frame *frame)
{
	return frame->range == 2 ? 1 : frame->range == 1 ? 2 : 0; // full, limited
}

static int color_standard(const struct gx_video_frame *frame)
{
	switch (frame->primaries && frame->primaries != 2 ? frame->primaries : frame->space) {
		case GX_BT709: return 1;
		case GX_BT601: return 2;
		case GX_BT601 + 1: return 4; // the same matrix, NTSC's primaries
		case GX_BT2020: return 6;
		default: return 0;
	}
}

static int color_transfer(const struct gx_video_frame *frame)
{
	switch (frame->transfer) {
		case GX_PQ: return 6;
		case GX_HLG: return 7;
		case 0:
		case 2: return 0;
		default: return 3; // an ordinary video's
	}
}

JNIEXPORT jint JNICALL Java_android_media_MediaCodec_native_1receive(JNIEnv *env, jclass class, jlong decoder, jlongArray picture)
{
	struct gx_video_frame frame;
	long result = gx_video_receive(decoder, &frame);

	if (result == 1) {
		(*env)->SetLongArrayRegion(env, picture, 0, 6, (jlong[]){frame.width, frame.height, frame.pts, color_range(&frame), color_standard(&frame), color_transfer(&frame)});
		set_video_colours(frame.range == 2, frame.space, frame.transfer, frame.primaries); // VLC copies the picture and says nothing of them
	}
	return result > 0 ? result : 0;
}

JNIEXPORT void JNICALL Java_android_media_MediaCodec_native_1show(JNIEnv *env, jclass class, jlong decoder, jlong window, jint on_time)
{
	if (window)
		surface_place_show_decoded(((struct ANativeWindow *)_PTR(window))->place, decoder, on_time);
}

JNIEXPORT void JNICALL Java_android_media_MediaCodec_native_1drop(JNIEnv *env, jclass class, jlong decoder)
{
	gx_video_drop(decoder);
}

JNIEXPORT jboolean JNICALL Java_android_media_MediaCodec_native_1copy(JNIEnv *env, jclass class, jlong decoder, jobject to, jint stride, jint rows)
{
	uint8_t *y = (*env)->GetDirectBufferAddress(env, to), *u = y + (size_t)stride * rows, *v = u + (size_t)stride / 2 * (rows / 2);

	return gx_video_copy(decoder, y, stride, u, stride / 2, v, stride / 2) == 0;
}

JNIEXPORT void JNICALL Java_android_media_MediaCodec_native_1flush(JNIEnv *env, jclass class, jlong decoder)
{
	gx_video_flush(decoder);
}

JNIEXPORT jlong JNICALL Java_android_media_MediaCodec_native_1setSurface(JNIEnv *env, jclass class, jlong old_window, jobject surface)
{
	if (old_window)
		ANativeWindow_release(_PTR(old_window));
	return _INTPTR(ANativeWindow_fromSurface(env, surface));
}

JNIEXPORT void JNICALL Java_android_media_MediaCodec_native_1close(JNIEnv *env, jclass class, jlong decoder, jlong window)
{
	gx_video_close(decoder);
	set_video_colours(0, 0, 0, 0);
	if (window)
		ANativeWindow_release(_PTR(window));
}
