#include <gtk/gtk.h>
#include <pango/pango.h>

#include "../defines.h"
#include "../util.h"
#include "../generated_headers/android_text_Layout.h"
#include "../graphics/AndroidPaint.h"

/* Java counts UTF-16 units, Pango bytes. */
static int utf16_offset(const char *text, int byte_index)
{
	int offset = 0;
	for (const char *p = text; *p && p - text < byte_index; p = g_utf8_next_char(p))
		offset += g_utf8_get_char(p) >= 0x10000 ? 2 : 1;
	return offset;
}

static int byte_index(const char *text, int utf16_offset)
{
	const char *p = text;
	while (*p && utf16_offset > 0) {
		utf16_offset -= g_utf8_get_char(p) >= 0x10000 ? 2 : 1;
		p = g_utf8_next_char(p);
	}
	return p - text;
}

/* rtl: the text is read from right to left, or with by_paragraph those parts that don't tell */
JNIEXPORT jlong JNICALL Java_android_text_Layout_native_1constructor(JNIEnv *env, jclass clazz, jstring text, jlong paint, jint width, jboolean rtl, jboolean by_paragraph)
{
	PangoLayout *layout = android_paint_create_layout(env, _PTR(paint), text, rtl);
	pango_layout_set_auto_dir(layout, by_paragraph);
	pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_width(layout, width == -1 ? -1 : width * PANGO_SCALE);
	return _INTPTR(layout);
}

/* the text from start to end as the paint says: font, size, color and lines */
JNIEXPORT void JNICALL Java_android_text_Layout_native_1set_1span(JNIEnv *env, jclass clazz, jlong layout, jint start, jint end, jlong paint_ptr, jint background)
{
	PangoLayout *pango_layout = _PTR(layout);
	struct AndroidPaint *paint = _PTR(paint_ptr);
	const char *text = pango_layout_get_text(pango_layout);
	PangoAttrList *attrs = pango_layout_get_attributes(pango_layout);
	attrs = attrs ? pango_attr_list_copy(attrs) : pango_attr_list_new();
	PangoAttribute *span[] = {
		pango_attr_font_desc_new(paint->font),
		pango_attr_foreground_new(paint->color.red * 65535, paint->color.green * 65535, paint->color.blue * 65535),
		pango_attr_foreground_alpha_new(MAX(1, paint->color.alpha * 65535)),
		pango_attr_letter_spacing_new(paint->letter_spacing * pango_font_description_get_size(paint->font)),
		pango_attr_underline_new(paint->underline ? PANGO_UNDERLINE_SINGLE : PANGO_UNDERLINE_NONE),
		pango_attr_strikethrough_new(paint->strike_thru),
		background ? pango_attr_background_new((background >> 16 & 0xFF) * 257, (background >> 8 & 0xFF) * 257, (background & 0xFF) * 257) : NULL,
		background ? pango_attr_background_alpha_new(MAX(1, (background >> 24 & 0xFF) * 257)) : NULL,
	};
	int start_index = byte_index(text, start);
	int end_index = byte_index(text, end);
	for (guint i = 0; i < G_N_ELEMENTS(span); i++) {
		if (!span[i])
			continue;
		span[i]->start_index = start_index;
		span[i]->end_index = end_index;
		pango_attr_list_change(attrs, span[i]);
	}
	pango_layout_set_attributes(pango_layout, attrs);
	pango_attr_list_unref(attrs);
}

/* a gap of that size instead of the text from start to end; whoever put it there draws into it */
JNIEXPORT void JNICALL Java_android_text_Layout_native_1set_1gap(JNIEnv *env, jclass clazz, jlong layout, jint start, jint end, jint width, jint ascent, jint descent)
{
	PangoLayout *pango_layout = _PTR(layout);
	const char *text = pango_layout_get_text(pango_layout);
	PangoAttrList *attrs = pango_layout_get_attributes(pango_layout);
	attrs = attrs ? pango_attr_list_copy(attrs) : pango_attr_list_new();
	PangoRectangle rect = {0, ascent * PANGO_SCALE, width * PANGO_SCALE, (descent - ascent) * PANGO_SCALE};
	PangoAttribute *shape = pango_attr_shape_new(&rect, &rect);
	shape->start_index = byte_index(text, start);
	shape->end_index = byte_index(text, end);
	pango_attr_list_change(attrs, shape);
	pango_layout_set_attributes(pango_layout, attrs);
	pango_attr_list_unref(attrs);
}

/* from one baseline to the next */
JNIEXPORT void JNICALL Java_android_text_Layout_native_1set_1line_1height(JNIEnv *env, jclass clazz, jlong layout, jint height)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoAttrList *attrs = pango_layout_get_attributes(pango_layout);
	attrs = attrs ? pango_attr_list_copy(attrs) : pango_attr_list_new();
	pango_attr_list_change(attrs, pango_attr_line_height_new_absolute(height * PANGO_SCALE));
	pango_layout_set_attributes(pango_layout, attrs);
	pango_attr_list_unref(attrs);
}

/* Pango puts the box of each font in the middle of that height, and a line gets as high as all boxes together:
 * with a symbol from another font, lines were drawn further apart than Layout.java says. So one font of a line counts. */
JNIEXPORT void JNICALL Java_android_text_Layout_native_1level_1lines(JNIEnv *env, jclass clazz, jlong layout)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoFont *main_font = pango_context_load_font(pango_layout_get_context(pango_layout), pango_layout_get_font_description(pango_layout));
	PangoAttrList *attrs = NULL;

	for (GSList *lines = pango_layout_get_lines_readonly(pango_layout); lines; lines = lines->next) {
		GSList *runs = ((PangoLayoutLine *)lines->data)->runs;
		PangoFont *counts = NULL;
		for (GSList *l = runs; l; l = l->next) {
			PangoFont *font = ((PangoLayoutRun *)l->data)->item->analysis.font;
			if (!counts || font == main_font)
				counts = font;
		}
		for (GSList *l = runs; l; l = l->next) {
			PangoItem *item = ((PangoLayoutRun *)l->data)->item;
			if (item->analysis.font == counts)
				continue;
			if (!attrs)
				attrs = pango_attr_list_copy(pango_layout_get_attributes(pango_layout));
			PangoAttribute *flat = pango_attr_line_height_new_absolute(1);
			flat->start_index = item->offset;
			flat->end_index = item->offset + item->length;
			pango_attr_list_change(attrs, flat);
		}
	}
	if (attrs) {
		pango_layout_set_attributes(pango_layout, attrs);
		pango_attr_list_unref(attrs);
	}
	g_object_unref(main_font);
}

JNIEXPORT void JNICALL Java_android_text_Layout_native_1set_1alignment(JNIEnv *env, jclass clazz, jlong layout, jint alignment)
{
	pango_layout_set_alignment(_PTR(layout), alignment);
}

JNIEXPORT void JNICALL Java_android_text_Layout_native_1set_1width(JNIEnv *env, jclass clazz, jlong layout, jint width)
{
	PangoLayout *pango_layout = _PTR(layout);
	pango_layout_set_width(pango_layout, width * PANGO_SCALE);
}

JNIEXPORT jint JNICALL Java_android_text_Layout_native_1get_1width(JNIEnv *env, jclass clazz, jlong layout)
{
	PangoLayout *pango_layout = _PTR(layout);
	return pango_layout_get_width(pango_layout) / PANGO_SCALE;
}

JNIEXPORT jint JNICALL Java_android_text_Layout_native_1get_1line_1count(JNIEnv *env, jclass clazz, jlong layout)
{
	PangoLayout *pango_layout = _PTR(layout);
	return pango_layout_get_line_count(pango_layout);
}

JNIEXPORT jint JNICALL Java_android_text_Layout_native_1get_1line_1start(JNIEnv *env, jclass clazz, jlong layout, jint line)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoLayoutLine *pango_line = pango_layout_get_line_readonly(pango_layout, line);
	return utf16_offset(pango_layout_get_text(pango_layout), pango_layout_line_get_start_index(pango_line));
}

JNIEXPORT jint JNICALL Java_android_text_Layout_native_1get_1line_1end(JNIEnv *env, jclass clazz, jlong layout, jint line)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoLayoutLine *pango_line = pango_layout_get_line_readonly(pango_layout, line);
	return utf16_offset(pango_layout_get_text(pango_layout), pango_layout_line_get_start_index(pango_line) + pango_layout_line_get_length(pango_line));
}

JNIEXPORT jboolean JNICALL Java_android_text_Layout_native_1is_1line_1rtl(JNIEnv *env, jclass clazz, jlong layout, jint line)
{
	return pango_layout_line_get_resolved_direction(pango_layout_get_line_readonly(_PTR(layout), line)) == PANGO_DIRECTION_RTL;
}

JNIEXPORT jboolean JNICALL Java_android_text_Layout_native_1is_1char_1rtl(JNIEnv *env, jclass clazz, jlong layout, jint offset)
{
	PangoLayout *pango_layout = _PTR(layout);
	return pango_layout_get_direction(pango_layout, byte_index(pango_layout_get_text(pango_layout), offset)) == PANGO_DIRECTION_RTL;
}

static void get_line_rect(PangoLayout *pango_layout, jint line, PangoRectangle *logical_rect)
{
	PangoLayoutIter *pango_iter = pango_layout_get_iter(pango_layout);
	while (line-- > 0 && pango_layout_iter_next_line(pango_iter))
		;
	pango_layout_iter_get_line_extents(pango_iter, NULL, logical_rect);
	pango_layout_iter_free(pango_iter);
}

JNIEXPORT jfloat JNICALL Java_android_text_Layout_native_1get_1line_1left(JNIEnv *env, jclass clazz, jlong layout, jint line)
{
	PangoRectangle logical_rect;
	get_line_rect(_PTR(layout), line, &logical_rect);
	return (float)logical_rect.x / PANGO_SCALE;
}

JNIEXPORT jfloat JNICALL Java_android_text_Layout_native_1get_1line_1right(JNIEnv *env, jclass clazz, jlong layout, jint line)
{
	PangoRectangle logical_rect;
	get_line_rect(_PTR(layout), line, &logical_rect);
	return (float)(logical_rect.x + logical_rect.width) / PANGO_SCALE;
}

JNIEXPORT jfloat JNICALL Java_android_text_Layout_native_1get_1line_1width(JNIEnv *env, jclass clazz, jlong layout, jint line)
{
	PangoRectangle logical_rect;
	get_line_rect(_PTR(layout), line, &logical_rect);
	return (float)logical_rect.width / PANGO_SCALE;
}

/* The dots stand for the first letter that is left out, so they are read to its side, as on Android: they get its level in the
 * whole paragraph. On their own they would have the direction of the line. */
static void append_dots(GString *shown, PangoLayoutLine *line, const char *text)
{
	const char *left_out = text + shown->len;
	if (*left_out != '\n') { /* that is read as its paragraph is */
		for (const char *next; (next = strchr(text, '\n')) && next < left_out;)
			text = next + 1;
		PangoDirection direction = pango_layout_line_get_resolved_direction(line);
		guint8 *levels = pango_log2vis_get_embedding_levels(text, strcspn(text, "\n"), &direction);
		int level = levels[g_utf8_pointer_to_offset(text, left_out)];
		g_free(levels);
		for (int i = direction == PANGO_DIRECTION_RTL; i < level; i++)
			g_string_append(shown, i % 2 ? "\u202D" : "\u202E\u200F"); /* odd levels are read from right to left; the mark is for signs before a number */
	}
	g_string_append(shown, "\u2026");
}

/* Returns whether something is left out. */
JNIEXPORT jboolean JNICALL Java_android_text_Layout_native_1set_1ellipsize(JNIEnv *env, jclass clazz, jlong layout, jint ellipsize_mode, jint max_lines)
{
	PangoLayout *pango_layout = _PTR(layout);
	pango_layout_set_ellipsize(pango_layout, (PangoEllipsizeMode)ellipsize_mode);
	pango_layout_set_height(pango_layout, -max_lines);
	if (pango_layout_get_line_count(pango_layout) <= max_lines && !pango_layout_is_ellipsized(pango_layout))
		return FALSE;

	/*
	 * Pango counts the lines of each paragraph, Android those of the text. And Pango's own dots take no line height,
	 * so the last line would sink by a pixel. Hence the dots become part of the text, which is cut again if they don't fit.
	 */
	char *text = g_strdup(pango_layout_get_text(pango_layout));
	int length = strlen(text), end = length, last;
	do {
		last = end;
		int lines = pango_layout_get_line_count(pango_layout);
		PangoLayoutLine *line = pango_layout_get_line_readonly(pango_layout, MIN(lines, max_lines) - 1);
		if (lines > max_lines) {
			if (end == length) {
				end = pango_layout_line_get_start_index(line) + pango_layout_line_get_length(line);
			} else {
				const PangoLogAttr *shown = pango_layout_get_log_attrs_readonly(pango_layout, NULL);
				do
					end = g_utf8_prev_char(text + end) - text;
				while (!shown[g_utf8_pointer_to_offset(text, text + end)].is_cursor_position);
			}
			while (end > 0 && g_ascii_isspace(text[end - 1]))
				end--;
		} else if (ellipsize_mode == PANGO_ELLIPSIZE_END) {
			for (GSList *l = line->runs; l; l = l->next) {
				PangoItem *item = ((PangoLayoutRun *)l->data)->item;
				if (item->analysis.flags & PANGO_ANALYSIS_FLAG_IS_ELLIPSIS)
					end = item->offset;
			}
		}
		if (end < last) {
			GString *shown = g_string_new_len(text, end);
			append_dots(shown, line, text);
			pango_layout_set_text(pango_layout, shown->str, shown->len);
			g_string_free(shown, TRUE);
		}
	} while (end < last);
	g_free(text);
	return TRUE;
}

/* baseline: where Android wants the first one */
JNIEXPORT void JNICALL Java_android_text_Layout_native_1draw(JNIEnv *env, jclass clazz, jlong layout, jlong snapshot_ptr, jlong paint_ptr, jint baseline)
{
	PangoLayout *pango_layout = PANGO_LAYOUT(_PTR(layout));
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	struct AndroidPaint *android_paint = _PTR(paint_ptr);
	float y = baseline - (float)pango_layout_get_baseline(pango_layout) / PANGO_SCALE;

	gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(0, y));
	android_paint_draw_layout(android_paint, snapshot, pango_layout, &android_paint->color);
	gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(0, -y));
}

JNIEXPORT jint JNICALL Java_android_text_Layout_native_1get_1line_1for_1offset(JNIEnv *env, jclass clazz, jlong layout, jint offset)
{
	PangoLayout *pango_layout = _PTR(layout);
	int line;
	pango_layout_index_to_line_x(pango_layout, byte_index(pango_layout_get_text(pango_layout), offset), FALSE, &line, NULL);
	return line;
}

JNIEXPORT jfloat JNICALL Java_android_text_Layout_native_1get_1primary_1horizontal(JNIEnv *env, jclass clazz, jlong layout, jint offset)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoRectangle cursor_rect;
	pango_layout_get_cursor_pos(pango_layout, byte_index(pango_layout_get_text(pango_layout), offset), &cursor_rect, NULL);
	return (jfloat)cursor_rect.x / PANGO_SCALE;
}

JNIEXPORT jfloat JNICALL Java_android_text_Layout_native_1get_1secondary_1horizontal(JNIEnv *env, jclass clazz, jlong layout, jint offset)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoRectangle cursor_rect;
	pango_layout_get_cursor_pos(pango_layout, byte_index(pango_layout_get_text(pango_layout), offset), NULL, &cursor_rect);
	return (jfloat)cursor_rect.x / PANGO_SCALE;
}

JNIEXPORT jint JNICALL Java_android_text_Layout_native_1get_1offset_1for_1horizontal(JNIEnv *env, jclass clazz, jlong layout, jint line, jfloat x)
{
	PangoLayout *pango_layout = _PTR(layout);
	PangoLayoutLine *pango_line = pango_layout_get_line_readonly(pango_layout, line);
	const char *text = pango_layout_get_text(pango_layout);
	int index, trailing;
	pango_layout_line_x_to_index(pango_line, x * PANGO_SCALE, &index, &trailing);
	return utf16_offset(text, g_utf8_offset_to_pointer(text + index, trailing) - text);
}

JNIEXPORT jfloat JNICALL Java_android_text_Layout_native_1get_1desired_1width(JNIEnv *env, jclass clazz, jlong layout)
{
	PangoLayout *pango_layout = _PTR(layout);
	int width;
	pango_layout_get_size(pango_layout, &width, NULL);
	return (jfloat)width / PANGO_SCALE;
}

JNIEXPORT void JNICALL Java_android_text_Layout_native_1free(JNIEnv *env, jclass clazz, jlong layout)
{
	release_on_main_thread(g_object_unref, _PTR(layout));
}
