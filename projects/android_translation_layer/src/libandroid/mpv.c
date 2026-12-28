/*
 * mpv draws on an Android Surface with GL only, which apps do not have here
 * (bionic_eglGetDisplay()). Its other way out is the render API: whoever uses
 * libmpv gets every picture, subtitles included, drawn into memory. So the
 * calls that give mpv a Surface, as mpv-android's libplayer.so makes them, end
 * up here, and a thread shows the pictures as ANativeWindow_lock() does.
 *
 * The linker takes functions named bionic_* in place of the library's own.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "native_window.h"
#include "original.h"

/* What is used here of mpv/client.h and mpv/render.h */
enum { MPV_FORMAT_STRING = 1, MPV_FORMAT_INT64 = 4 };
enum { MPV_EVENT_NONE = 0, MPV_EVENT_PROPERTY_CHANGE = 22 };
enum { MPV_RENDER_UPDATE_FRAME = 1 };
enum {
	MPV_RENDER_PARAM_API_TYPE = 1,
	MPV_RENDER_PARAM_SKIP_RENDERING = 13,
	MPV_RENDER_PARAM_SW_SIZE = 17,
	MPV_RENDER_PARAM_SW_FORMAT,
	MPV_RENDER_PARAM_SW_STRIDE,
	MPV_RENDER_PARAM_SW_POINTER,
};
typedef struct mpv_handle mpv_handle;
typedef struct mpv_render_context mpv_render_context;
typedef struct { int type; void *data; } mpv_render_param;
typedef struct { const char *name; int format; void *data; } mpv_event_property;
typedef struct { int event_id, error; uint64_t reply_userdata; void *data; } mpv_event;

typedef struct { int32_t width, height, stride, format; void *bits; uint32_t reserved[6]; } ANativeWindow_Buffer;
int32_t ANativeWindow_setBuffersGeometry(struct ANativeWindow *window, int32_t width, int32_t height, int32_t format);
int32_t ANativeWindow_getWidth(struct ANativeWindow *window);
int32_t ANativeWindow_getHeight(struct ANativeWindow *window);
int32_t ANativeWindow_lock(struct ANativeWindow *window, ANativeWindow_Buffer *buffer, void *dirty);
int32_t ANativeWindow_unlockAndPost(struct ANativeWindow *window);
#define FORMAT_RGBA_8888 1

JNIEnv *get_jni_env(void);

/* pictures are never larger than the console's screen */
#define MAX_WIDTH 1920

struct output {
	mpv_handle *observer;
	mpv_render_context *render;
	jobject surface;
	JavaVM *vm;
	GThread *thread;
	GMutex lock;
	GCond cond;
	bool fresh, end; // guarded by the lock
};

static GMutex outputs_lock;
static GHashTable *outputs; // by mpv_handle

static struct original_library mpv_library = { "libmpv.so", "mpv_client_name" };
#define real(name) original(&mpv_library, name)
#define REAL(function, type, ...) ((type (*)(__VA_ARGS__))real(#function))

/* The view's shape, as large as the video needs to be drawn pixel for pixel. */
static bool picture_size(struct ANativeWindow *window, const int64_t video[2], int size[2])
{
	int width, height;
	double scale;

	ANativeWindow_setBuffersGeometry(window, 0, 0, FORMAT_RGBA_8888);
	width = ANativeWindow_getWidth(window);
	height = ANativeWindow_getHeight(window);
	if (width <= 0 || height <= 0)
		return false;
	scale = MAX((double)video[0] / width, (double)video[1] / height);
	scale = MIN(MAX(scale, 1), (double)MAX_WIDTH / width);
	size[0] = (int)(width * scale + 0.5) & ~1;
	size[1] = (int)(height * scale + 0.5) & ~1;
	return true;
}

/* False if the window is gone. */
static bool show_picture(struct output *output, struct ANativeWindow *window, const int64_t video[2])
{
	ANativeWindow_Buffer buffer;
	size_t stride;
	int size[2], error;

	if (!picture_size(window, video, size))
		return false;
	ANativeWindow_setBuffersGeometry(window, size[0], size[1], FORMAT_RGBA_8888);
	if (ANativeWindow_lock(window, &buffer, NULL))
		return false;
	stride = (size_t)buffer.stride * 4;
	error = REAL(mpv_render_context_render, int, mpv_render_context *, mpv_render_param *)(output->render, (mpv_render_param[]){
		{ MPV_RENDER_PARAM_SW_SIZE, size },
		{ MPV_RENDER_PARAM_SW_FORMAT, "rgb0" },
		{ MPV_RENDER_PARAM_SW_STRIDE, &stride },
		{ MPV_RENDER_PARAM_SW_POINTER, buffer.bits },
		{ 0 },
	});
	if (error) {
		fprintf(stderr, "mpv: a picture of %dx%d is not drawn: %d\n", size[0], size[1], error);
		return true;
	}
	return !ANativeWindow_unlockAndPost(window);
}

static gpointer output_thread(gpointer data)
{
	struct output *output = data;
	mpv_event *(*wait_event)(mpv_handle *, double) = real("mpv_wait_event");
	uint64_t (*update)(mpv_render_context *) = real("mpv_render_context_update");
	struct ANativeWindow *window = NULL;
	int64_t video[2] = { 0 };
	JNIEnv *env;

	(*output->vm)->AttachCurrentThread(output->vm, (void **)&env, NULL);
	for (;;) {
		mpv_event *event;

		g_mutex_lock(&output->lock);
		while (!output->fresh && !output->end)
			g_cond_wait(&output->cond, &output->lock);
		output->fresh = false;
		if (output->end)
			break;
		g_mutex_unlock(&output->lock);

		/* Asking mpv for the size instead could wait for its main thread, which may wait for this one. */
		while ((event = wait_event(output->observer, 0))->event_id != MPV_EVENT_NONE) {
			mpv_event_property *property = event->data;

			if (event->event_id == MPV_EVENT_PROPERTY_CHANGE)
				video[event->reply_userdata] = property->format == MPV_FORMAT_INT64 ? *(int64_t *)property->data : 0;
		}
		if (!(update(output->render) & MPV_RENDER_UPDATE_FRAME))
			continue;
		/* The app gives mpv the surface before there is a window behind it, which can also go and come again. */
		if (!window)
			window = ANativeWindow_fromSurface(env, output->surface);
		if (!window) {
			REAL(mpv_render_context_render, int, mpv_render_context *, mpv_render_param *)(output->render,
				(mpv_render_param[]){ { MPV_RENDER_PARAM_SKIP_RENDERING, &(int){ 1 } }, { 0 } });
		} else if (!show_picture(output, window, video)) {
			ANativeWindow_release(window);
			window = NULL;
		}
	}
	g_mutex_unlock(&output->lock);
	if (window)
		ANativeWindow_release(window);
	(*output->vm)->DetachCurrentThread(output->vm);
	return NULL;
}

static void on_update(void *data)
{
	struct output *output = data;

	g_mutex_lock(&output->lock);
	output->fresh = true;
	g_cond_signal(&output->cond);
	g_mutex_unlock(&output->lock);
}

static void output_free(struct output *output)
{
	if (output->thread) {
		g_mutex_lock(&output->lock);
		output->end = true;
		g_cond_signal(&output->cond);
		g_mutex_unlock(&output->lock);
		g_thread_join(output->thread);
	}
	if (output->render)
		REAL(mpv_render_context_free, void, mpv_render_context *)(output->render);
	if (output->observer)
		REAL(mpv_destroy, void, mpv_handle *)(output->observer);
	g_mutex_clear(&output->lock);
	g_cond_clear(&output->cond);
	g_free(output);
}

static void detach(mpv_handle *mpv)
{
	struct output *output = NULL;

	g_mutex_lock(&outputs_lock);
	if (outputs)
		g_hash_table_steal_extended(outputs, mpv, NULL, (gpointer *)&output);
	g_mutex_unlock(&outputs_lock);
	if (output)
		output_free(output);
}

static int attach(mpv_handle *mpv, jobject surface)
{
	int (*set)(mpv_handle *, const char *, const char *) = real("mpv_set_property_string");
	int (*observe)(mpv_handle *, uint64_t, const char *, int) = real("mpv_observe_property");
	struct output *output = g_new0(struct output, 1);
	JNIEnv *env = get_jni_env();
	int error;

	output->surface = surface; // a global reference of the app's, valid until it detaches
	(*env)->GetJavaVM(env, &output->vm);
	g_mutex_init(&output->lock);
	g_cond_init(&output->cond);

	/* swscale has quick paths from YUV to RGB, but not with mpv's usual settings */
	set(mpv, "sws-fast", "yes");
	set(mpv, "sws-scaler", "bilinear");
	set(mpv, "sws-allow-zimg", "no");
	error = REAL(mpv_render_context_create, int, mpv_render_context **, mpv_handle *, mpv_render_param *)(&output->render, mpv,
		(mpv_render_param[]){ { MPV_RENDER_PARAM_API_TYPE, "sw" }, { 0 } });
	if (error) {
		fprintf(stderr, "mpv: no pictures: %d\n", error);
		output->render = NULL;
		output_free(output);
		return error;
	}
	output->observer = REAL(mpv_create_weak_client, mpv_handle *, mpv_handle *, const char *)(mpv, "picture");
	observe(output->observer, 0, "dwidth", MPV_FORMAT_INT64);
	observe(output->observer, 1, "dheight", MPV_FORMAT_INT64);
	output->thread = g_thread_new("mpv picture", output_thread, output);
	REAL(mpv_render_context_set_update_callback, void, mpv_render_context *, void (*)(void *), void *)(output->render, on_update, output);

	g_mutex_lock(&outputs_lock);
	if (!outputs)
		outputs = g_hash_table_new(NULL, NULL);
	g_hash_table_insert(outputs, mpv, output);
	g_mutex_unlock(&outputs_lock);
	return 0;
}

int bionic_mpv_set_option(mpv_handle *mpv, const char *name, int format, void *data)
{
	int64_t surface;

	if (strcmp(name, "wid") || format != MPV_FORMAT_INT64)
		return REAL(mpv_set_option, int, mpv_handle *, const char *, int, void *)(mpv, name, format, data);
	surface = *(int64_t *)data;
	detach(mpv);
	return surface ? attach(mpv, (jobject)surface) : 0;
}

/* Any output but none is this one. Before the app gives a surface it is none too: this output would fail, and mpv then
 * gives up the video of a film that it has opened already. The app names its output again after the surface. */
static const char *video_output(mpv_handle *mpv, const char *name, const char *value)
{
	bool attached;

	if (strcmp(name, "vo"))
		return value;
	g_mutex_lock(&outputs_lock);
	attached = outputs && g_hash_table_contains(outputs, mpv);
	g_mutex_unlock(&outputs_lock);
	return attached && strcmp(value, "null") ? "libmpv" : "null";
}

int bionic_mpv_set_option_string(mpv_handle *mpv, const char *name, const char *value)
{
	return REAL(mpv_set_option_string, int, mpv_handle *, const char *, const char *)(mpv, name, video_output(mpv, name, value));
}

int bionic_mpv_set_property(mpv_handle *mpv, const char *name, int format, void *data)
{
	const char *value;

	if (format == MPV_FORMAT_STRING) {
		value = video_output(mpv, name, *(const char **)data);
		data = &value;
	}
	return REAL(mpv_set_property, int, mpv_handle *, const char *, int, void *)(mpv, name, format, data);
}

void bionic_mpv_terminate_destroy(mpv_handle *mpv)
{
	detach(mpv);
	REAL(mpv_terminate_destroy, void, mpv_handle *)(mpv);
}
