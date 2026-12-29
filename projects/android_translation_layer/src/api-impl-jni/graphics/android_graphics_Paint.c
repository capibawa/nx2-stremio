#include <glib.h>
#include <gsk/gsk.h>
#include <gtk/gtk.h>
#include <hb-ot.h>
#include <hb.h>
#include <math.h>
#include <pango/pangocairo.h>

#include "../defines.h"
#include "../util.h"
#include "AndroidPaint.h"
#include "pango/pango-font.h"

#include "../generated_headers/android_graphics_Paint.h"

JNIEXPORT jlong JNICALL Java_android_graphics_Paint_native_1create(JNIEnv *env, jclass clazz)
{
	struct AndroidPaint *paint = g_new0(struct AndroidPaint, 1);
	paint->color.alpha = 1.f;
	paint->gsk_stroke = gsk_stroke_new(1);
	paint->font = pango_font_description_new();
	paint->is_fill = true;
	return _INTPTR(paint);
}

JNIEXPORT jlong JNICALL Java_android_graphics_Paint_native_1clone(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	struct AndroidPaint *clone = g_memdup2(paint, sizeof(struct AndroidPaint));
	clone->gsk_stroke = gsk_stroke_copy(paint->gsk_stroke);
	clone->font = pango_font_description_copy(paint->font);
	if (clone->shader)
		g_rc_box_acquire(clone->shader);
	return _INTPTR(clone);
}

static void android_paint_free(struct AndroidPaint *paint)
{
	gsk_stroke_free(paint->gsk_stroke);
	pango_font_description_free(paint->font);
	if (paint->shader)
		android_shader_unref(paint->shader);
	g_free(paint);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1recycle(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	release_on_main_thread((GDestroyNotify)android_paint_free, _PTR(paint_ptr)); /* the shader's count is not atomic */
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1shader(JNIEnv *env, jclass clazz, jlong paint_ptr, jlong shader_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	if (shader_ptr)
		g_rc_box_acquire(_PTR(shader_ptr));
	if (paint->shader)
		android_shader_unref(paint->shader);
	paint->shader = _PTR(shader_ptr);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1color(JNIEnv *env, jclass clazz, jlong paint_ptr, jint color)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	paint->color.red = ((color >> 16) & 0xFF) / 255.f;
	paint->color.green = ((color >> 8) & 0xFF) / 255.f;
	paint->color.blue = ((color >> 0) & 0xFF) / 255.f;
	paint->color.alpha = ((color >> 24) & 0xFF) / 255.f;
}

JNIEXPORT jint JNICALL Java_android_graphics_Paint_native_1get_1color(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	return ((int)(paint->color.red * 0xFF) << 16) + ((int)(paint->color.green * 0xFF) << 8) + ((int)(paint->color.blue * 0xFF) << 0) + ((int)(paint->color.alpha * 0xFF) << 24);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1alpha(JNIEnv *env, jclass clazz, jlong paint_ptr, jint alpha)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	paint->color.alpha = (alpha & 0xFF) / 255.f;
}

JNIEXPORT int JNICALL Java_android_graphics_Paint_native_1get_1alpha(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	return (int)(paint->color.alpha * 0xFF);
}

#define STYLE_FILL            0
#define STYLE_STROKE          1
#define STYLE_FILL_AND_STROKE 2

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1style(JNIEnv *env, jclass clazz, jlong paint_ptr, jint style)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	paint->is_fill = style == STYLE_FILL || style == STYLE_FILL_AND_STROKE;
	paint->is_stroke = style == STYLE_STROKE || style == STYLE_FILL_AND_STROKE;
}

JNIEXPORT jint JNICALL Java_android_graphics_Paint_native_1get_1style(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	if (paint->is_fill && paint->is_stroke)
		return STYLE_FILL_AND_STROKE;
	else if (paint->is_fill)
		return STYLE_FILL;
	else
		return STYLE_STROKE;
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1stroke_1width(JNIEnv *env, jclass clazz, jlong paint_ptr, jfloat width)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	/* TODO: width of 0 means "single pixel width, no matter what",
	 * meanwile width of 1 should care about scaling;
	 * The problem is, 0 is not a valid value for gsk_stroke_set_line_width,
	 * so at least change it to 1 for now */
	if (width == 0)
		width = 1;
	gsk_stroke_set_line_width(paint->gsk_stroke, width);
}

JNIEXPORT jfloat JNICALL Java_android_graphics_Paint_native_1get_1stroke_1width(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	return gsk_stroke_get_line_width(paint->gsk_stroke);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1stroke_1cap(JNIEnv *env, jclass clazz, jlong paint_ptr, jint cap)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	gsk_stroke_set_line_cap(paint->gsk_stroke, cap);
}

JNIEXPORT jint JNICALL Java_android_graphics_Paint_native_1get_1stroke_1cap(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	return gsk_stroke_get_line_cap(paint->gsk_stroke);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1stroke_1join(JNIEnv *env, jclass clazz, jlong paint_ptr, jint join)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	gsk_stroke_set_line_join(paint->gsk_stroke, join);
}

JNIEXPORT jint JNICALL Java_android_graphics_Paint_native_1get_1stroke_1join(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	return gsk_stroke_get_line_join(paint->gsk_stroke);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1text_1size(JNIEnv *env, jclass clazz, jlong paint_ptr, jfloat size)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	pango_font_description_set_absolute_size(paint->font, roundf(size * PANGO_SCALE));
}

JNIEXPORT jfloat JNICALL Java_android_graphics_Paint_native_1get_1text_1size(JNIEnv *env, jclass clazz, jlong paint_ptr)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	return (jfloat)pango_font_description_get_size(paint->font) / PANGO_SCALE;
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1color_1filter(JNIEnv *env, jclass clazz, jlong paint_ptr, jint mode, jint color)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	paint->tint = (GdkRGBA){ ((color >> 16) & 0xFF) / 255.f, ((color >> 8) & 0xFF) / 255.f, (color & 0xFF) / 255.f, ((color >> 24) & 0xFF) / 255.f };
	paint->use_color_filter = mode != -1;
}

extern GtkWidget *window;

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1get_1text_1bounds(JNIEnv *env, jclass clazz, jlong paint_ptr, jstring text_ptr, jobject bounds)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	PangoLayout *layout = android_paint_create_layout(env, paint, text_ptr, FALSE);
	PangoRectangle rect;
	pango_layout_get_pixel_extents(layout, &rect, NULL);
	rect.y -= (float)pango_layout_get_baseline(layout) / PANGO_SCALE;
	if (paint->alignment == PANGO_ALIGN_CENTER)
		rect.x -= rect.width / 2.f;
	else if (paint->alignment == PANGO_ALIGN_RIGHT)
		rect.x -= rect.width;
	_SET_INT_FIELD(bounds, "left", rect.x);
	_SET_INT_FIELD(bounds, "top", rect.y);
	_SET_INT_FIELD(bounds, "right", rect.x + rect.width);
	_SET_INT_FIELD(bounds, "bottom", rect.y + rect.height);
	g_object_unref(layout);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1text_1align(JNIEnv *env, jclass clazz, jlong paint_ptr, jint align)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	paint->alignment = align;
}

/* The font's bounding box, as a share of its size: Android keeps room for it above and below a text. */
static void get_bounding_box(PangoFont *font, float *above, float *below)
{
	hb_blob_t *head = hb_face_reference_table(hb_font_get_face(pango_font_get_hb_font(font)), HB_TAG('h', 'e', 'a', 'd'));
	unsigned length;
	const guint8 *data = (const guint8 *)hb_blob_get_data(head, &length);
	if (length >= 44) {
		float units = data[18] << 8 | data[19];
		*above = (gint16)(data[42] << 8 | data[43]) / units;
		*below = -(gint16)(data[38] << 8 | data[39]) / units;
	}
	hb_blob_destroy(head);
}

void android_paint_get_metrics(struct AndroidPaint *paint, struct android_font_metrics *metrics)
{
	PangoContext *context = gtk_widget_get_pango_context(window);
	float size = (float)pango_font_description_get_size(paint->font) / PANGO_SCALE;
	PangoFont *font = pango_context_load_font(context, paint->font);
	hb_font_extents_t extents;
	float above = 0, below = 0;

	/* not Pango's own metrics: cairo rounds those up */
	hb_font_get_h_extents(pango_font_get_hb_font(font), &extents);
	metrics->ascent = -(float)extents.ascender / PANGO_SCALE;
	metrics->descent = -(float)extents.descender / PANGO_SCALE;
	metrics->leading = (float)extents.line_gap / PANGO_SCALE;
	get_bounding_box(font, &above, &below);
	metrics->top = MIN(metrics->ascent, -above * size);
	metrics->bottom = MAX(metrics->descent, below * size);
	g_object_unref(font);
}

JNIEXPORT jfloat JNICALL Java_android_graphics_Paint_native_1get_1font_1metrics(JNIEnv *env, jclass clazz, jlong paint_ptr, jobject metrics)
{
	struct android_font_metrics m;
	android_paint_get_metrics(_PTR(paint_ptr), &m);
	if (metrics) {
		_SET_FLOAT_FIELD(metrics, "top", m.top);
		_SET_FLOAT_FIELD(metrics, "ascent", m.ascent);
		_SET_FLOAT_FIELD(metrics, "descent", m.descent);
		_SET_FLOAT_FIELD(metrics, "bottom", m.bottom);
		_SET_FLOAT_FIELD(metrics, "leading", m.leading);
	}
	return m.descent - m.ascent + m.leading;
}

JNIEXPORT jint JNICALL Java_android_graphics_Paint_native_1get_1font_1metrics_1int(JNIEnv *env, jclass clazz, jlong paint_ptr, jobject metrics)
{
	struct android_font_metrics m;
	android_paint_get_metrics(_PTR(paint_ptr), &m);
	int ascent = lroundf(m.ascent), descent = lroundf(m.descent), leading = lroundf(m.leading);
	if (metrics) {
		_SET_INT_FIELD(metrics, "top", (int)floorf(m.top));
		_SET_INT_FIELD(metrics, "ascent", ascent);
		_SET_INT_FIELD(metrics, "descent", descent);
		_SET_INT_FIELD(metrics, "bottom", (int)ceilf(m.bottom));
		_SET_INT_FIELD(metrics, "leading", leading);
	}
	return descent - ascent + leading;
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1typeface(JNIEnv *env, jclass clazz, jlong paint_ptr, jstring family_jstr, jint weight, jboolean italic)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	const char *family = family_jstr ? (*env)->GetStringUTFChars(env, family_jstr, NULL) : NULL;
	if (family) {
		pango_font_description_set_family(paint->font, family);
		(*env)->ReleaseStringUTFChars(env, family_jstr, family);
	} else {
		pango_font_description_unset_fields(paint->font, PANGO_FONT_MASK_FAMILY);
	}
	pango_font_description_set_weight(paint->font, weight);
	pango_font_description_set_style(paint->font, italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1letter_1spacing(JNIEnv *env, jclass clazz, jlong paint_ptr, jfloat spacing)
{
	((struct AndroidPaint *)_PTR(paint_ptr))->letter_spacing = spacing;
}

JNIEXPORT void JNICALL Java_android_graphics_Paint_native_1set_1text_1lines(JNIEnv *env, jclass clazz, jlong paint_ptr, jboolean underline, jboolean strike_thru)
{
	struct AndroidPaint *paint = _PTR(paint_ptr);
	paint->underline = underline;
	paint->strike_thru = strike_thru;
}

PangoAttrList *android_paint_text_attributes(struct AndroidPaint *paint)
{
	PangoAttrList *attrs = NULL;
	if (paint->letter_spacing || paint->underline || paint->strike_thru)
		attrs = pango_attr_list_new();
	if (paint->letter_spacing)
		pango_attr_list_insert(attrs, pango_attr_letter_spacing_new(paint->letter_spacing * pango_font_description_get_size(paint->font)));
	if (paint->underline)
		pango_attr_list_insert(attrs, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
	if (paint->strike_thru)
		pango_attr_list_insert(attrs, pango_attr_strikethrough_new(TRUE));
	return attrs;
}

static hb_font_t *(*create_hb_font)(PangoFont *font);
static hb_font_funcs_t *whole_widths;

static hb_position_t get_whole_width(hb_font_t *font, void *in_units, hb_codepoint_t glyph, void *user_data)
{
	int size, units = hb_face_get_upem(hb_font_get_face(font)) * (PANGO_SCALE / 64);
	hb_font_get_scale(font, &size, NULL);
	int width = ((gint64)hb_font_get_glyph_h_advance(in_units, glyph) * size + units / 2) / units;
	return (width + 32) / 64 * PANGO_SCALE;
}

static hb_font_t *create_whole_hb_font(PangoFont *font)
{
	hb_font_t *exact = create_hb_font(font);
	hb_font_t *in_units = hb_font_create_sub_font(exact); /* the exact one's widths are rounded to 1/1024 */
	hb_font_t *whole = hb_font_create_sub_font(exact);
	int units = hb_face_get_upem(hb_font_get_face(exact));
	hb_ot_font_set_funcs(in_units);
	hb_font_set_scale(in_units, units, units);
	hb_font_set_funcs(whole, whole_widths, in_units, (hb_destroy_func_t)hb_font_destroy);
	hb_font_destroy(exact);
	return whole;
}

/* Letters are as wide as whole pixels on Android: FreeType rounds to 1/64 and then to whole ones. Pango only does the second,
 * so a space of 4.498 had 4 in place of 5, and lines broke at other words. */
void android_paint_init(void)
{
	PangoContext *context = pango_font_map_create_context(pango_cairo_font_map_get_default());
	PangoFontDescription *any = pango_font_description_from_string("Sans");
	PangoFont *font = pango_context_load_font(context, any);
	PangoFontClass *class = g_type_class_ref(G_OBJECT_TYPE(font));
	whole_widths = hb_font_funcs_create();
	hb_font_funcs_set_glyph_h_advance_func(whole_widths, get_whole_width, NULL, NULL);
	create_hb_font = class->create_hb_font;
	class->create_hb_font = create_whole_hb_font;
	g_object_unref(font);
	pango_font_description_free(any);
	g_object_unref(context);
}

/* JNI's own UTF-8 writes characters beyond the first 65536 (emoji) in a way Pango refuses. */
PangoLayout *android_paint_create_layout(JNIEnv *env, struct AndroidPaint *paint, jstring text, bool rtl)
{
	PangoContext *context = gtk_widget_get_pango_context(window);
	if (rtl) { /* the window's own reads from left to right */
		context = gtk_widget_create_pango_context(window);
		pango_context_set_base_dir(context, PANGO_DIRECTION_RTL);
	}
	PangoLayout *layout = pango_layout_new(context);
	if (rtl)
		g_object_unref(context);
	pango_layout_set_font_description(layout, paint->font);
	const jchar *chars = (*env)->GetStringChars(env, text, NULL);
	GString *str = g_string_new(NULL);
	for (jsize i = 0, n = (*env)->GetStringLength(env, text); i < n; i++) {
		gunichar c = chars[i];
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && chars[i + 1] >= 0xDC00 && chars[i + 1] < 0xE000)
			c = 0x10000 + ((c - 0xD800) << 10) + (chars[++i] - 0xDC00);
		else if (c == 0 || (c >= 0xD800 && c < 0xE000))
			c = 0xFFFD;
		g_string_append_unichar(str, c);
	}
	(*env)->ReleaseStringChars(env, text, chars);
	pango_layout_set_text(layout, str->str, str->len);
	g_string_free(str, TRUE);
	PangoAttrList *attrs = android_paint_text_attributes(paint);
	pango_layout_set_attributes(layout, attrs);
	if (attrs)
		pango_attr_list_unref(attrs);
	return layout;
}

/*
 * The outline of a text. GTK draws a stroke with the processor, and keeps it on the GPU for as long as it
 * gets the same path. So each letter of a font has one path, wherever it is used: subtitles can have signs
 * in them as drawings, of which the app shows the numbers, tens of thousands of letters at once.
 */
typedef struct {
	PangoRenderer parent_instance;
	GtkSnapshot *snapshot;
	const GskStroke *stroke;
	GdkRGBA color;
} OutlineRenderer;
typedef PangoRendererClass OutlineRendererClass;
G_DEFINE_TYPE(OutlineRenderer, outline_renderer, PANGO_TYPE_RENDERER)

static GskPath *glyph_path(PangoFont *font, PangoGlyph glyph)
{
	GHashTable *paths = g_object_get_data(G_OBJECT(font), "outlines");
	if (!paths) {
		paths = g_hash_table_new_full(NULL, NULL, NULL, (GDestroyNotify)gsk_path_unref);
		g_object_set_data_full(G_OBJECT(font), "outlines", paths, (GDestroyNotify)g_hash_table_unref);
	}
	GskPath *path = g_hash_table_lookup(paths, GUINT_TO_POINTER(glyph));
	if (path)
		return path;

	cairo_surface_t *nowhere = cairo_recording_surface_create(CAIRO_CONTENT_ALPHA, NULL);
	cairo_t *cr = cairo_create(nowhere);
	cairo_set_scaled_font(cr, pango_cairo_font_get_scaled_font(PANGO_CAIRO_FONT(font)));
	cairo_glyph_path(cr, &(cairo_glyph_t){ glyph, 0, 0 }, 1);
	cairo_path_t *drawn = cairo_copy_path(cr);
	GskPathBuilder *builder = gsk_path_builder_new();
	gsk_path_builder_add_cairo_path(builder, drawn);
	path = gsk_path_builder_free_to_path(builder);
	cairo_path_destroy(drawn);
	cairo_destroy(cr);
	cairo_surface_destroy(nowhere);
	g_hash_table_insert(paths, GUINT_TO_POINTER(glyph), path);
	return path;
}

static void outline_renderer_draw_glyph(PangoRenderer *renderer, PangoFont *font, PangoGlyph glyph, double x, double y)
{
	OutlineRenderer *outline = (OutlineRenderer *)renderer;
	if (glyph & PANGO_GLYPH_UNKNOWN_FLAG) /* a box in place of a letter that no font has */
		return;
	GskPath *path = glyph_path(font, glyph);
	if (gsk_path_is_empty(path))
		return;
	gtk_snapshot_translate(outline->snapshot, &GRAPHENE_POINT_INIT(x, y));
	gtk_snapshot_append_stroke(outline->snapshot, path, outline->stroke, &outline->color);
	gtk_snapshot_translate(outline->snapshot, &GRAPHENE_POINT_INIT(-x, -y));
}

/* the lines under and through a text */
static void outline_renderer_draw_rectangle(PangoRenderer *renderer, PangoRenderPart part, int x, int y, int width, int height)
{
	OutlineRenderer *outline = (OutlineRenderer *)renderer;
	if (part == PANGO_RENDER_PART_BACKGROUND)
		return;
	GskPathBuilder *builder = gsk_path_builder_new();
	gsk_path_builder_add_rect(builder, &GRAPHENE_RECT_INIT((float)x / PANGO_SCALE, (float)y / PANGO_SCALE, (float)width / PANGO_SCALE, (float)height / PANGO_SCALE));
	GskPath *path = gsk_path_builder_free_to_path(builder);
	gtk_snapshot_append_stroke(outline->snapshot, path, outline->stroke, &outline->color);
	gsk_path_unref(path);
}

static void outline_renderer_class_init(OutlineRendererClass *class)
{
	class->draw_glyph = outline_renderer_draw_glyph;
	class->draw_rectangle = outline_renderer_draw_rectangle;
}

static void outline_renderer_init(OutlineRenderer *outline)
{
}

/* in the paint's style: Stremio's subtitles are drawn a second time with a pen, for their outline */
void android_paint_draw_layout(struct AndroidPaint *paint, GtkSnapshot *snapshot, PangoLayout *layout, const GdkRGBA *color)
{
	if (paint->is_stroke) {
		OutlineRenderer *outline = g_object_new(outline_renderer_get_type(), NULL);
		outline->snapshot = snapshot;
		outline->stroke = paint->gsk_stroke;
		outline->color = *color;
		outline->color.alpha = 1; /* the letters' outlines lie over each other a little */
		if (color->alpha < 1)
			gtk_snapshot_push_opacity(snapshot, color->alpha);
		pango_renderer_draw_layout(PANGO_RENDERER(outline), layout, 0, 0);
		if (color->alpha < 1)
			gtk_snapshot_pop(snapshot);
		g_object_unref(outline);
	}
	if (paint->is_fill)
		gtk_snapshot_append_layout(snapshot, layout, color);
}

JNIEXPORT jfloat JNICALL Java_android_graphics_Paint_native_1measure_1text(JNIEnv *env, jclass clazz, jlong paint_ptr, jstring text)
{
	PangoLayout *layout = android_paint_create_layout(env, _PTR(paint_ptr), text, FALSE);
	int width;
	pango_layout_get_size(layout, &width, NULL);
	g_object_unref(layout);
	return (float)width / PANGO_SCALE;
}
