/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * parts of this file originally from AOSP:
 *
 * Copyright (C) 2010 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License")
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <stdint.h>
#include <stdlib.h>

#include <gtk/gtk.h>

#include <assert.h>
#include <dlfcn.h>
#include <errno.h>

#include <jni.h>

// FIXME: put the header in a common place
#include "../api-impl-jni/defines.h"

#include "native_window.h"
#include "../api-impl-jni/widgets/android_view_SurfaceView.h"
#include <gxhost.h>

/**
 * Transforms that can be applied to buffers as they are displayed to a window.
 *
 * Supported transforms are any combination of horizontal mirror, vertical
 * mirror, and clockwise 90 degree rotation, in that order. Rotations of 180
 * and 270 degrees are made up of those basic transforms.
 */
enum ANativeWindowTransform {
	ANATIVEWINDOW_TRANSFORM_IDENTITY = 0x00,
	ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL = 0x01,
	ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL = 0x02,
	ANATIVEWINDOW_TRANSFORM_ROTATE_90 = 0x04,

	ANATIVEWINDOW_TRANSFORM_ROTATE_180 = ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL | ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL,
	ANATIVEWINDOW_TRANSFORM_ROTATE_270 = ANATIVEWINDOW_TRANSFORM_ROTATE_180 | ANATIVEWINDOW_TRANSFORM_ROTATE_90,
};

/* AHARDWAREBUFFER_FORMAT_*, and HAL_PIXEL_FORMAT_YV12 of the platform */
#define FORMAT_RGBA_8888 1
#define FORMAT_RGB_565 4
#define FORMAT_YV12 0x32315659

/**
 * Opaque type that provides access to a native window.
 *
 * A pointer can be obtained using {@link ANativeWindow_fromSurface()}.
 */
typedef struct ANativeWindow ANativeWindow;

/**
 * Struct that represents a windows buffer.
 *
 * A pointer can be obtained using {@link ANativeWindow_lock()}.
 */
typedef struct ANativeWindow_Buffer {
	// The number of pixels that are show horizontally.
	int32_t width;

	// The number of pixels that are shown vertically.
	int32_t height;

	// The number of *pixels* that a line in the buffer takes in
	// memory. This may be >= width.
	int32_t stride;

	// The format of the buffer. One of AHARDWAREBUFFER_FORMAT_*
	int32_t format;

	// The actual bits.
	void *bits;

	// Do not touch.
	uint32_t reserved[6];
} ANativeWindow_Buffer;

/**
 * Acquire a reference on the given {@link ANativeWindow} object. This prevents the object
 * from being deleted until the reference is removed.
 */
void ANativeWindow_acquire(struct ANativeWindow *native_window)
{
	native_window->refcount++;
}

void ANativeWindow_release(struct ANativeWindow *native_window)
{
	native_window->refcount--;
	if (native_window->refcount == 0) {
		if (native_window->place)
			surface_place_unref(native_window->place);
		free(native_window->bits);
		free(native_window);
	}
}

/* The size of the buffers: what was asked for, or that of the view. */
static void buffer_size(ANativeWindow *window, int *width, int *height)
{
	*width = window->buffer_width;
	*height = window->buffer_height;
	if (!*width && window->place) {
		g_mutex_lock(&window->place->lock);
		*width = window->place->right - window->place->left;
		*height = window->place->bottom - window->place->top;
		g_mutex_unlock(&window->place->lock);
	} else if (!*width) {
		*width = gtk_widget_get_width(window->surface_view_widget);
		*height = gtk_widget_get_height(window->surface_view_widget);
	}
}

int32_t ANativeWindow_getWidth(struct ANativeWindow *native_window)
{
	int width, height;
	buffer_size(native_window, &width, &height);
	return width;
}

int32_t ANativeWindow_getHeight(struct ANativeWindow *native_window)
{
	int width, height;
	buffer_size(native_window, &width, &height);
	return height;
}

/**
 * Return the current pixel format (AHARDWAREBUFFER_FORMAT_*) of the window surface.
 *
 * \return a negative value on error.
 */
int32_t ANativeWindow_getFormat(ANativeWindow *window)
{
	return window->format;
}

/**
 * Change the format and size of the window buffers.
 *
 * The width and height control the number of pixels in the buffers, not the
 * dimensions of the window on screen. If these are different than the
 * window's physical size, then its buffer will be scaled to match that size
 * when compositing it to the screen. The width and height must be either both zero
 * or both non-zero.
 *
 * For all of these parameters, if 0 is supplied then the window's base
 * value will come back in force.
 *
 * \param width width of the buffers in pixels.
 * \param height height of the buffers in pixels.
 * \param format one of AHARDWAREBUFFER_FORMAT_* constants.
 * \return 0 for success, or a negative value on error.
 */
int32_t ANativeWindow_setBuffersGeometry(ANativeWindow *window,
                                         int32_t width, int32_t height, int32_t format)
{
	if (width < 0 || height < 0 || !width != !height)
		return -EINVAL;
	window->buffer_width = width;
	window->buffer_height = height;
	window->format = format ? format : FORMAT_RGBA_8888;
	return 0;
}

/**
 * Lock the window's next drawing surface for writing.
 * inOutDirtyBounds is used as an in/out parameter, upon entering the
 * function, it contains the dirty region, that is, the region the caller
 * intends to redraw. When the function returns, inOutDirtyBounds is updated
 * with the actual area the caller needs to redraw -- this region is often
 * extended by {@link ANativeWindow_lock}.
 *
 * \return 0 for success, or a negative value on error.
 */

typedef void ARect;

static size_t yuv_size(int stride, int height)
{
	return (size_t)stride * height + (size_t)stride * ((height + 1) / 2);
}

static int rgb_pixel(int format)
{
	return format == FORMAT_RGB_565 ? 2 : format == FORMAT_RGBA_8888 ? 4 : 0;
}

/*
 * RGB behind the planes becomes the YV12 in them, as BT.709 has it. Compiled
 * once for each format, and with vector instructions: this is done for every
 * pixel of a video.
 */
__attribute__((always_inline)) static inline void rows_to_yuv(ANativeWindow *window, int format)
{
	int stride = window->buffer_stride, height = window->height;
	uint8_t *restrict y = window->bits, *restrict v = y + (size_t)stride * height, *restrict u = v + (size_t)stride / 2 * ((height + 1) / 2);
	const uint8_t *rgb = y + yuv_size(stride, height);

#define RED(x) (format == FORMAT_RGB_565 ? (wide[x] >> 8 & 0xf8) | wide[x] >> 13 : bytes[4 * (x)])
#define GREEN(x) (format == FORMAT_RGB_565 ? (wide[x] >> 3 & 0xfc) | (wide[x] >> 9 & 3) : bytes[4 * (x) + 1])
#define BLUE(x) (format == FORMAT_RGB_565 ? (wide[x] << 3 & 0xf8) | (wide[x] >> 2 & 7) : bytes[4 * (x) + 2])
	for (int row = 0; row < height; row++, rgb += (size_t)stride * rgb_pixel(format), y += stride) {
		const uint16_t *wide = (const uint16_t *)rgb;
		const uint8_t *bytes = rgb;

		for (int x = 0; x < stride; x++)
			y[x] = (uint16_t)(47 * RED(x) + 157 * GREEN(x) + 16 * BLUE(x) + 4224) >> 8;
		if (row & 1)
			continue;
		for (int x = 0; x < stride / 2; x++) {
			int16_t r = RED(2 * x), g = GREEN(2 * x), b = BLUE(2 * x);

			u[x] = ((int16_t)(112 * b - 26 * r - 86 * g + 128) >> 8) + 128;
			v[x] = ((int16_t)(112 * r - 102 * g - 10 * b + 128) >> 8) + 128;
		}
		u += stride / 2;
		v += stride / 2;
	}
}

static void rgb_to_yuv(ANativeWindow *window)
{
	if (window->format == FORMAT_RGB_565)
		rows_to_yuv(window, FORMAT_RGB_565);
	else
		rows_to_yuv(window, FORMAT_RGBA_8888);
}

static gint video_colours; // a byte each

void set_video_colours(int full_range, int space, int transfer, int primaries)
{
	g_atomic_int_set(&video_colours, full_range | space << 8 | transfer << 16 | primaries << 24);
}

/* native_window_api_connect() and _disconnect(): who draws needs no telling here. */
static int perform(ANativeWindow *window, int operation, ...)
{
	enum { API_CONNECT = 13, API_DISCONNECT = 14 };

	if (operation == API_CONNECT || operation == API_DISCONNECT)
		return 0;
	fprintf(stderr, "ANativeWindow: operation %d is not known\n", operation);
	return -ENOSYS;
}

static ANativeWindow *locked; // the last one
static const uint8_t *locked_bits;
static GMutex locked_lock;

bool window_shows_planes(const uint8_t *bits, const struct gx_picture *planes)
{
	bool found;

	g_mutex_lock(&locked_lock);
	found = locked && locked_bits == bits && planes->width == locked->width && planes->height == locked->height && !g_atomic_int_get(&locked->place->over);
	if (found)
		locked->planes = *planes;
	g_mutex_unlock(&locked_lock);
	return found;
}

int32_t ANativeWindow_lock(ANativeWindow *window, ANativeWindow_Buffer *outBuffer,
                           ARect *inOutDirtyBounds)
{
	int width, height;
	size_t size;

	/* The host shows videos: ExoPlayer draws YV12, VLC RGB 565, mpv.c RGBA. */
	if (window->format != FORMAT_YV12 && !rgb_pixel(window->format)) {
		fprintf(stderr, "ANativeWindow_lock: format 0x%x is not supported\n", window->format);
		return -EINVAL;
	}
	buffer_size(window, &width, &height);
	if (!window->place || width <= 0 || height <= 0)
		return -ENODEV; // the surface is gone
	window->buffer_stride = (width + 31) & ~31;
	size = yuv_size(window->buffer_stride, height);
	size += (size_t)window->buffer_stride * height * rgb_pixel(window->format);
	if (size > window->room) {
		free(window->bits);
		window->bits = aligned_alloc(64, (size + 63) & ~(size_t)63);
		window->room = window->bits ? size : 0;
		if (!window->bits)
			return -ENOMEM;
		window->width = 0;
	}
	/* VLC asks for more rows than its picture has and leaves them as they are: black, not green */
	if (window->format == FORMAT_YV12 && (width != window->width || height != window->height)) {
		memset(window->bits, 16, (size_t)window->buffer_stride * height);
		memset(window->bits + (size_t)window->buffer_stride * height, 128, (size_t)window->buffer_stride * ((height + 1) / 2));
	}
	window->width = width;
	window->height = height;
	*outBuffer = (ANativeWindow_Buffer){
		.width = width,
		.height = height,
		.stride = window->buffer_stride,
		.format = window->format,
		.bits = rgb_pixel(window->format) ? window->bits + yuv_size(window->buffer_stride, height) : window->bits,
	};
	g_mutex_lock(&locked_lock);
	locked = window;
	locked_bits = outBuffer->bits;
	g_mutex_unlock(&locked_lock);
	return 0;
}

/**
 * Unlock the window's drawing surface after previously locking it,
 * posting the new buffer to the display.
 *
 * \return 0 for success, or a negative value on error.
 */
int32_t ANativeWindow_unlockAndPost(ANativeWindow *window)
{
	struct surface_place *place = window->place;
	guint colours = g_atomic_int_get(&video_colours);
	struct gx_picture planes = window->planes;
	int uv_stride = window->buffer_stride / 2;
	const uint8_t *v = window->bits + (size_t)window->buffer_stride * window->height;
	struct gx_picture picture = {
		.y = window->bits,
		.u = v + (size_t)uv_stride * ((window->height + 1) / 2),
		.v = v,
		.y_stride = window->buffer_stride,
		.uv_stride = uv_stride,
		.uv_step = 1,
		.width = window->width,
		.height = window->height,
		.colours = { .transfer = colours >> 16 & 255, .primaries = colours >> 24 },
	};
	g_mutex_lock(&locked_lock);
	locked = NULL;
	g_mutex_unlock(&locked_lock);
	if (planes.y) {
		planes.colours = (struct gx_colours){ colours & 255, colours >> 8 & 255, colours >> 16 & 255, colours >> 24 };
		window->planes.y = NULL;
		return surface_place_show(place, &planes) ? 0 : -ENODEV;
	}
	if (g_atomic_int_get(&place->over) && window->format == FORMAT_RGBA_8888) {
		gsize stride = (gsize)window->buffer_stride * 4;
		GBytes *bytes = g_bytes_new(window->bits + yuv_size(window->buffer_stride, window->height), stride * window->height);
		/* only VLC draws on such a surface, and it does not multiply its colours by their alpha */
		GdkTexture *texture = gdk_memory_texture_new(window->width, window->height, GDK_MEMORY_R8G8B8A8, bytes, stride);

		g_bytes_unref(bytes);
		return surface_place_show_over(place, texture) ? 0 : -ENODEV;
	}
	if (rgb_pixel(window->format)) {
		rgb_to_yuv(window);
		picture.colours.space = GX_BT709;
	} else {
		picture.colours.full_range = colours & 255;
		picture.colours.space = colours >> 8 & 255;
	}
	return surface_place_show(place, &picture) ? 0 : -ENODEV;
}

int32_t ANativeWindow_setFrameRate(ANativeWindow *window, float frameRate, int8_t compatibility)
{
	return 0; // success
}

/**
 * Set a transform that will be applied to future buffers posted to the window.
 *
 * \param transform combination of {@link ANativeWindowTransform} flags
 * \return 0 for success, or -EINVAL if \p transform is invalid
 */
int32_t ANativeWindow_setBuffersTransform(ANativeWindow *window, int32_t transform)
{
	return -1;
}

ANativeWindow *ANativeWindow_fromSurface(JNIEnv *env, jobject surface)
{
	GtkWidget *widget = _PTR(_GET_LONG_FIELD(surface, "widget"));
	ANativeWindow *native_window;

	if (!widget)
		return NULL; // destroyed
	native_window = calloc(1, sizeof(ANativeWindow));
	native_window->perform = perform;
	native_window->refcount = 1;
	native_window->format = FORMAT_RGBA_8888;
	native_window->surface_view_widget = gtk_widget_get_first_child(widget);
	native_window->place = surface_place_ref(SURFACE_VIEW_WIDGET(native_window->surface_view_widget)->place);
	buffer_size(native_window, &native_window->width, &native_window->height);
	return native_window;
}

ANativeWindow *ANativeWindow_fromSurfaceTexture(JNIEnv *env, jobject surfaceTexture)
{
	return NULL;
}
