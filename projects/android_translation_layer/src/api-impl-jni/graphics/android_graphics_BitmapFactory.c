#include <gtk/gtk.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include <jpeglib.h>
#include <webp/decode.h>

#include "../defines.h"
#include "../util.h"
#include "painting.h"

#include "../generated_headers/android_graphics_BitmapFactory.h"

struct _JavaInputStream {
	GInputStream parent_instance;

	jobject is;
	jbyteArray storage;
	int storage_size;
};

G_DECLARE_FINAL_TYPE(JavaInputStream, java_input_stream, ATL, JAVA_INPUT_STREAM, GInputStream);

static gssize java_input_stream_read(GInputStream *gstream, void *buffer, gsize count, GCancellable *cancellable, GError **error)
{
	JavaInputStream *stream = ATL_JAVA_INPUT_STREAM(gstream);
	JNIEnv *env = get_jni_env();

	count = J__InputStream__read(env, stream->is, stream->storage, 0, MIN(count, stream->storage_size));
	if ((*env)->ExceptionCheck(env)) { // the app gets it when the decoder returns
		g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "the stream could not be read");
		return -1;
	}
	if (count == -1) { // end of stream
		return 0;
	}
	(*env)->GetByteArrayRegion(env, stream->storage, 0, count, buffer);

	return count;
}

static void java_input_stream_class_init(JavaInputStreamClass *klass)
{
	klass->parent_class.read_fn = java_input_stream_read;
}

static void java_input_stream_init(JavaInputStream *self)
{
}

G_DEFINE_TYPE(JavaInputStream, java_input_stream, G_TYPE_INPUT_STREAM)

static GInputStream *java_input_stream_new(JNIEnv *env, jobject is, jbyteArray storage)
{
	JavaInputStream *stream = g_object_new(java_input_stream_get_type(), NULL);
	stream->is = is;
	stream->storage = storage;
	stream->storage_size = (*env)->GetArrayLength(env, storage);
	return &stream->parent_instance;
}

/* what cairo draws, so that showing a picture doesn't convert it each time */
#define PIXEL_FORMAT GDK_MEMORY_DEFAULT

/* reads the size from the file's header; false if it is no WebP, PNG or JPEG */
static gboolean read_size(const uint8_t *data, gsize size, int *width, int *height)
{
	if (WebPGetInfo(data, size, width, height))
		return TRUE;
	if (size >= 24 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8)) {
		*width = data[16] << 24 | data[17] << 16 | data[18] << 8 | data[19];
		*height = data[20] << 24 | data[21] << 16 | data[22] << 8 | data[23];
		return TRUE;
	}
	if (size < 4 || data[0] != 0xFF || data[1] != 0xD8)
		return FALSE;
	for (gsize i = 2; i + 9 <= size && data[i] == 0xFF;) { /* JPEG: find the start of frame */
		uint8_t marker = data[i + 1];
		if (marker == 0xFF) {
			i++;
			continue;
		}
		if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
			*height = data[i + 5] << 8 | data[i + 6];
			*width = data[i + 7] << 8 | data[i + 8];
			return TRUE;
		}
		i += 2 + (data[i + 2] << 8 | data[i + 3]);
	}
	return FALSE;
}

/* the size the picture is to be decoded to, by the rules of Android's decoder */
static void scaled_size(JNIEnv *env, jobject opts, const uint8_t *data, int sample, int *width, int *height)
{
	if (sample > 1) {
		gboolean round_up = data[0] == 0xFF; /* JPEG */
		*width = MAX(1, (*width + (round_up ? sample - 1 : 0)) / sample);
		*height = MAX(1, (*height + (round_up ? sample - 1 : 0)) / sample);
	}
	int density = _GET_INT_FIELD(opts, "inDensity");
	int target = _GET_INT_FIELD(opts, "inTargetDensity");
	if (_GET_BOOL_FIELD(opts, "inScaled") && density && target && density != _GET_INT_FIELD(opts, "inScreenDensity")) {
		float scale = target / (float)density;
		*width = MAX(1, (int)(*width * scale + 0.5f));
		*height = MAX(1, (int)(*height * scale + 0.5f));
	}
}

static GdkTexture *texture_new_take(uint8_t *pixels, int width, int height)
{
	GBytes *bytes = g_bytes_new_take(pixels, (gsize)width * height * 4);
	GdkTexture *texture = gdk_memory_texture_new(width, height, PIXEL_FORMAT, bytes, width * 4);
	g_bytes_unref(bytes);
	painting_prepare(texture);
	return texture;
}

/* takes the pixels */
static GdkTexture *scale_pixels(uint8_t *src, int src_width, int src_height, int width, int height)
{
	if (width == src_width && height == src_height)
		return texture_new_take(src, width, height);

	uint8_t *dst = g_malloc((gsize)width * height * 4);
	cairo_surface_t *from = cairo_image_surface_create_for_data(src, CAIRO_FORMAT_ARGB32, src_width, src_height, src_width * 4);
	cairo_surface_t *to = cairo_image_surface_create_for_data(dst, CAIRO_FORMAT_ARGB32, width, height, width * 4);
	cairo_t *cr = cairo_create(to);
	cairo_scale(cr, width / (double)src_width, height / (double)src_height);
	cairo_set_source_surface(cr, from, 0, 0);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
	/* the fast filter leaves pixels out when the picture becomes smaller than half */
	gboolean small = src_width > 2 * width || src_height > 2 * height;
	cairo_pattern_set_filter(cairo_get_source(cr), small ? CAIRO_FILTER_GOOD : CAIRO_FILTER_BILINEAR);
	cairo_paint(cr);
	cairo_destroy(cr);
	cairo_surface_destroy(to);
	cairo_surface_destroy(from);
	g_free(src);
	return texture_new_take(dst, width, height);
}

struct jpeg_errors {
	struct jpeg_error_mgr manager;
	jmp_buf failed;
};

static void jpeg_failed(j_common_ptr info)
{
	longjmp(((struct jpeg_errors *)info->err)->failed, 1);
}

static void jpeg_no_message(j_common_ptr info)
{
}

/* As Android does, lets the decoder leave out what is not needed for a half, a quarter or an eighth of the size.
 * NULL: broken, too big for the memory, or of a kind that is left to GTK's decoder. */
static GdkTexture *decode_jpeg(const uint8_t *data, gsize size, int sample, int width, int height)
{
	struct jpeg_decompress_struct info;
	struct jpeg_errors errors;
	uint8_t *volatile pixels = NULL;

	info.err = jpeg_std_error(&errors.manager);
	errors.manager.error_exit = jpeg_failed;
	errors.manager.output_message = jpeg_no_message;
	jpeg_create_decompress(&info);
	if (setjmp(errors.failed)) {
		jpeg_destroy_decompress(&info);
		g_free(pixels);
		return NULL;
	}
	jpeg_mem_src(&info, data, size);
	jpeg_read_header(&info, TRUE);
	if (info.num_components == 4) { /* CMYK */
		jpeg_destroy_decompress(&info);
		return NULL;
	}
	info.scale_denom = sample >= 8 ? 8 : sample >= 4 ? 4 : sample >= 2 ? 2 : 1;
	info.out_color_space = JCS_EXT_BGRA; /* PIXEL_FORMAT */
	jpeg_start_decompress(&info);
	int src_width = info.output_width, src_height = info.output_height;
	gsize stride = (gsize)src_width * 4;
	if (!(pixels = g_try_malloc(stride * src_height)))
		longjmp(errors.failed, 1);
	while (info.output_scanline < src_height) {
		uint8_t *row = pixels + stride * info.output_scanline;
		jpeg_read_scanlines(&info, &row, 1);
	}
	jpeg_finish_decompress(&info);
	jpeg_destroy_decompress(&info);
	return scale_pixels(pixels, src_width, src_height, width, height);
}

static GdkTexture *decode_webp(const uint8_t *data, gsize size, int width, int height, GError **error)
{
	WebPDecoderConfig config;
	uint8_t *pixels = g_malloc((gsize)width * height * 4);

	WebPInitDecoderConfig(&config);
	config.options.use_scaling = 1;
	config.options.scaled_width = width;
	config.options.scaled_height = height;
	config.output.colorspace = MODE_bgrA;
	config.output.is_external_memory = 1;
	config.output.u.RGBA.rgba = pixels;
	config.output.u.RGBA.stride = width * 4;
	config.output.u.RGBA.size = (gsize)width * height * 4;
	if (WebPDecode(data, size, &config) != VP8_STATUS_OK) {
		g_free(pixels);
		g_set_error_literal(error, GDK_TEXTURE_ERROR, GDK_TEXTURE_ERROR_CORRUPT_IMAGE, "broken WebP picture");
		return NULL;
	}
	return texture_new_take(pixels, width, height);
}

/* GTK has a PNG decoder of its own, and a JPEG decoder for what decode_jpeg() leaves. What it leaves to
 * gdk-pixbuf would be decoded in processes of their own, and the console has only one. */
static GdkTexture *decode(JNIEnv *env, GBytes *bytes, jobject opts, GError **error)
{
	gsize size;
	const uint8_t *data = g_bytes_get_data(bytes, &size);
	int width, height, sample = 1;

	if (!read_size(data, size, &width, &height)) {
		g_set_error_literal(error, GDK_TEXTURE_ERROR, GDK_TEXTURE_ERROR_UNSUPPORTED_FORMAT, "neither WebP nor PNG nor JPEG");
		return NULL;
	}
	if (opts) {
		sample = _GET_INT_FIELD(opts, "inSampleSize");
		scaled_size(env, opts, data, sample, &width, &height);
		_SET_INT_FIELD(opts, "outWidth", width);
		_SET_INT_FIELD(opts, "outHeight", height);
		if (_GET_BOOL_FIELD(opts, "inJustDecodeBounds"))
			return NULL;
	}
	if (WebPGetInfo(data, size, NULL, NULL))
		return decode_webp(data, size, width, height, error);
	GdkTexture *texture = data[0] == 0xFF ? decode_jpeg(data, size, sample, width, height) : NULL;
	if (texture)
		return texture;
	texture = gdk_texture_new_from_bytes(bytes, error);
	if (!texture)
		return NULL;
	int src_width = gdk_texture_get_width(texture), src_height = gdk_texture_get_height(texture);
	uint8_t *pixels = g_malloc((gsize)src_width * src_height * 4);
	GdkTextureDownloader *downloader = gdk_texture_downloader_new(texture);
	gdk_texture_downloader_set_format(downloader, PIXEL_FORMAT);
	gdk_texture_downloader_download_into(downloader, pixels, (gsize)src_width * 4);
	gdk_texture_downloader_free(downloader);
	g_object_unref(texture);
	return scale_pixels(pixels, src_width, src_height, width, height);
}

JNIEXPORT jlong JNICALL Java_android_graphics_BitmapFactory_nativeDecodeStream(JNIEnv *env, jclass, jobject is, jbyteArray storage, jobject outPadding, jobject opts)
{
	GInputStream *stream = java_input_stream_new(env, is, storage);
	GOutputStream *memory = g_memory_output_stream_new_resizable();
	GError *error = NULL;
	GdkTexture *texture = NULL;

	if (g_output_stream_splice(memory, stream, G_OUTPUT_STREAM_SPLICE_CLOSE_TARGET, NULL, &error) >= 0) {
		GBytes *bytes = g_memory_output_stream_steal_as_bytes(G_MEMORY_OUTPUT_STREAM(memory));
		texture = decode(env, bytes, opts, &error);
		g_bytes_unref(bytes);
	}
	if (error) {
		if (!(*env)->ExceptionCheck(env)) /* else the app does not want the picture any more, or gets to know why */
			g_warning("BitmapFactory: %s", error->message);
		g_error_free(error);
	}
	g_object_unref(memory);
	g_object_unref(stream);
	return _INTPTR(texture);
}
