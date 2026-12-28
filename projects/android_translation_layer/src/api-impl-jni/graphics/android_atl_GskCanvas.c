#include <graphene.h>
#include <gtk/gtk.h>
#include <pango/pango.h>

#include "../defines.h"
#include "AndroidPaint.h"

#include "../generated_headers/android_atl_GskCanvas.h"

/* the color of whatever has just one: painting it so costs a tenth of a color matrix */
static GdkRGBA plain_color(struct AndroidPaint *paint)
{
	GdkRGBA color = paint->color;
	if (paint->use_color_filter) {
		color = paint->tint;
		color.alpha *= paint->color.alpha;
	}
	return color;
}

/* what the paint does to pictures and shaders */
static void push_paint_effects(GtkSnapshot *snapshot, struct AndroidPaint *paint)
{
	if (paint->use_color_filter) {
		graphene_matrix_t matrix;
		graphene_vec4_t offset;
		graphene_matrix_init_from_float(&matrix, (float[16]){ [15] = paint->tint.alpha });
		graphene_vec4_init(&offset, paint->tint.red, paint->tint.green, paint->tint.blue, 0);
		gtk_snapshot_push_color_matrix(snapshot, &matrix, &offset);
	}
	if (paint->color.alpha < 1.f)
		gtk_snapshot_push_opacity(snapshot, paint->color.alpha);
}

static void pop_paint_effects(GtkSnapshot *snapshot, struct AndroidPaint *paint)
{
	if (paint->color.alpha < 1.f)
		gtk_snapshot_pop(snapshot);
	if (paint->use_color_filter)
		gtk_snapshot_pop(snapshot);
}

/* the inside of the current clip, fill or stroke */
static void append_paint(GtkSnapshot *snapshot, struct AndroidPaint *paint, const graphene_rect_t *bounds)
{
	if (paint->shader) {
		android_shader_append(paint->shader, snapshot, bounds);
	} else {
		GdkRGBA color = plain_color(paint);
		if (color.alpha > 0) /* many views have an invisible background */
			gtk_snapshot_append_color(snapshot, &color, bounds);
	}
}

static void draw_path(GtkSnapshot *snapshot, GskPath *path, GskFillRule fill_rule, struct AndroidPaint *paint)
{
	graphene_rect_t bounds;
	if (paint->shader)
		push_paint_effects(snapshot, paint);
	if (paint->is_stroke && gsk_path_get_stroke_bounds(path, paint->gsk_stroke, &bounds)) {
		gtk_snapshot_push_stroke(snapshot, path, paint->gsk_stroke);
		append_paint(snapshot, paint, &bounds);
		gtk_snapshot_pop(snapshot);
	}
	if (paint->is_fill && gsk_path_get_bounds(path, &bounds)) {
		gtk_snapshot_push_fill(snapshot, path, fill_rule);
		append_paint(snapshot, paint, &bounds);
		gtk_snapshot_pop(snapshot);
	}
	if (paint->shader)
		pop_paint_effects(snapshot, paint);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawBitmap__JJIIIIJ(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong texture_ptr, jint x, jint y, jint width, jint height, jlong paint_ptr)
{
	GdkSnapshot *snapshot = (GdkSnapshot *)_PTR(snapshot_ptr);
	GdkTexture *texture = GDK_TEXTURE(_PTR(texture_ptr));
	struct AndroidPaint *paint = _PTR(paint_ptr);
	push_paint_effects(snapshot, paint);
	gtk_snapshot_append_texture(snapshot, texture, &GRAPHENE_RECT_INIT(x, y, width, height));
	pop_paint_effects(snapshot, paint);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawBitmap__JJIIIIIIIIJ(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong texture_ptr, jint x, jint y, jint width, jint height, jint src_x, jint src_y, jint src_width, jint src_height, jlong paint_ptr)
{
	GdkSnapshot *snapshot = (GdkSnapshot *)_PTR(snapshot_ptr);
	GdkTexture *texture = GDK_TEXTURE(_PTR(texture_ptr));
	struct AndroidPaint *paint = _PTR(paint_ptr);
	push_paint_effects(snapshot, paint);
	gtk_snapshot_push_clip(snapshot, &GRAPHENE_RECT_INIT(x, y, width, height));
	float xscale = width / (float)src_width;
	float yscale = height / (float)src_height;
	float scaled_width = gdk_texture_get_width(texture) * xscale;
	float scaled_height = gdk_texture_get_height(texture) * yscale;
	gtk_snapshot_append_texture(snapshot, texture, &GRAPHENE_RECT_INIT(x - src_x * xscale, y - src_y * yscale, scaled_width, scaled_height));
	gtk_snapshot_pop(snapshot);
	pop_paint_effects(snapshot, paint);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawRect(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat left, jfloat top, jfloat right, jfloat bottom, jlong paint_ptr)
{
	GdkSnapshot *snapshot = (GdkSnapshot *)_PTR(snapshot_ptr);
	struct AndroidPaint *paint = _PTR(paint_ptr);
	graphene_rect_t bounds = GRAPHENE_RECT_INIT(left, top, right - left, bottom - top);
	if (paint->is_stroke) {
		GskPathBuilder *builder = gsk_path_builder_new();
		gsk_path_builder_add_rect(builder, &bounds);
		GskPath *path = gsk_path_builder_free_to_path(builder);
		draw_path(snapshot, path, GSK_FILL_RULE_WINDING, paint);
		gsk_path_unref(path);
		return;
	}
	if (paint->shader)
		push_paint_effects(snapshot, paint);
	append_paint(snapshot, paint, &bounds);
	if (paint->shader)
		pop_paint_effects(snapshot, paint);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawPath(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong path_ptr, jint fill_rule, jlong paint_ptr)
{
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	GskPath *path = _PTR(path_ptr);
	struct AndroidPaint *paint = _PTR(paint_ptr);
	draw_path(snapshot, path, fill_rule, paint);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1pushOpacity(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat opacity)
{
	gtk_snapshot_push_opacity(GTK_SNAPSHOT(_PTR(snapshot_ptr)), opacity);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1translate(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat dx, jfloat dy)
{
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(dx, dy));
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1rotate(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat angle)
{
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	gtk_snapshot_rotate(snapshot, angle);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1save(JNIEnv *env, jclass this_class, jlong snapshot_ptr)
{
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	gtk_snapshot_save(snapshot);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1restore(JNIEnv *env, jclass this_class, jlong snapshot_ptr)
{
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	gtk_snapshot_restore(snapshot);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawLine(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat x0, jfloat y0, jfloat x1, jfloat y1, jlong paint_ptr)
{
	if (isnan(x0) || isnan(y0) || isnan(x1) || isnan(y1)) {
		return;
	}
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	struct AndroidPaint *paint = _PTR(paint_ptr);
	gtk_snapshot_save(snapshot);
	gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(x0, y0));
	float rotation = atan2(y1 - y0, x1 - x0);
	gtk_snapshot_rotate(snapshot, rotation * 180 / M_PI);
	float length = sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
	float stroke_width = gsk_stroke_get_line_width(paint->gsk_stroke);
	GskLineCap cap = gsk_stroke_get_line_cap(paint->gsk_stroke);
	float beyond = cap == GSK_LINE_CAP_BUTT ? 0 : stroke_width / 2;
	graphene_rect_t bounds = GRAPHENE_RECT_INIT(-beyond, -stroke_width / 2, length + 2 * beyond, stroke_width);
	GdkRGBA color = plain_color(paint);
	if (cap == GSK_LINE_CAP_ROUND) {
		GskRoundedRect round;
		gtk_snapshot_push_rounded_clip(snapshot, gsk_rounded_rect_init_from_rect(&round, &bounds, beyond));
	}
	gtk_snapshot_append_color(snapshot, &color, &bounds);
	if (cap == GSK_LINE_CAP_ROUND)
		gtk_snapshot_pop(snapshot);
	gtk_snapshot_restore(snapshot);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawLines(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloatArray points_arr, jint offset, jint count, jlong paint_ptr)
{
	jfloat *points = (*env)->GetFloatArrayElements(env, points_arr, NULL);
	for (int i = offset; i + 3 < offset + count; i += 4)
		Java_android_atl_GskCanvas_native_1drawLine(env, this_class, snapshot_ptr, points[i + 0], points[i + 1], points[i + 2], points[i + 3], paint_ptr);
	(*env)->ReleaseFloatArrayElements(env, points_arr, points, 0);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawText(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jstring text, jfloat x, jfloat y, jlong paint_ptr)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	struct AndroidPaint *paint = _PTR(paint_ptr);
	PangoLayout *layout = android_paint_create_layout(env, paint, text, FALSE);
	PangoRectangle rect;
	pango_layout_get_pixel_extents(layout, NULL, &rect);
	y -= (float)pango_layout_get_baseline(layout) / PANGO_SCALE;
	if (paint->alignment == PANGO_ALIGN_CENTER)
		x -= rect.width / 2.f;
	else if (paint->alignment == PANGO_ALIGN_RIGHT)
		x -= rect.width;
	GdkRGBA color = plain_color(paint);
	gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(x, y));
	android_paint_draw_layout(paint, snapshot, layout, &color);
	gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(-x, -y));
	g_object_unref(layout);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawRoundRect(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat left, jfloat top, jfloat right, jfloat bottom, jfloat rx, jfloat ry, jlong paint_ptr)
{
	GdkSnapshot *snapshot = (GdkSnapshot *)_PTR(snapshot_ptr);
	struct AndroidPaint *paint = _PTR(paint_ptr);
	GskRoundedRect round_rect;
	gsk_rounded_rect_init(&round_rect, &GRAPHENE_RECT_INIT(left, top, right - left, bottom - top), &GRAPHENE_SIZE_INIT(rx, ry), &GRAPHENE_SIZE_INIT(rx, ry), &GRAPHENE_SIZE_INIT(rx, ry), &GRAPHENE_SIZE_INIT(rx, ry));
	if (paint->is_stroke) {
		GskPathBuilder *builder = gsk_path_builder_new();
		gsk_path_builder_add_rounded_rect(builder, &round_rect);
		GskPath *path = gsk_path_builder_free_to_path(builder);
		draw_path(snapshot, path, GSK_FILL_RULE_WINDING, paint);
		gsk_path_unref(path);
		return;
	}
	if (paint->shader)
		push_paint_effects(snapshot, paint);
	gtk_snapshot_push_rounded_clip(snapshot, &round_rect);
	append_paint(snapshot, paint, &round_rect.bounds);
	gtk_snapshot_pop(snapshot);
	if (paint->shader)
		pop_paint_effects(snapshot, paint);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1scale(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat x, jfloat y)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	gtk_snapshot_scale(snapshot, x, y);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1concat(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong matrix_ptr)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	GskTransform *transform = android_matrix_to_transform(_PTR(matrix_ptr));
	gtk_snapshot_transform(snapshot, transform);
	gsk_transform_unref(transform);
}

/* a new snapshot with what was drawn on this one, as strongly as the paint is in the rectangle (inverted: as it is not) */
JNIEXPORT jlong JNICALL Java_android_atl_GskCanvas_native_1maskRect(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong matrix_ptr, jboolean inverted, jfloat left, jfloat top, jfloat right, jfloat bottom, jlong paint_ptr)
{
	GskRenderNode *drawn = gtk_snapshot_free_to_node(GTK_SNAPSHOT(_PTR(snapshot_ptr)));
	GtkSnapshot *mask_snapshot = gtk_snapshot_new();
	GtkSnapshot *snapshot = gtk_snapshot_new();
	Java_android_atl_GskCanvas_native_1concat(env, this_class, _INTPTR(mask_snapshot), matrix_ptr);
	Java_android_atl_GskCanvas_native_1drawRect(env, this_class, _INTPTR(mask_snapshot), left, top, right, bottom, paint_ptr);
	GskRenderNode *mask = gtk_snapshot_free_to_node(mask_snapshot);
	if (drawn && mask) {
		GskRenderNode *masked = gsk_mask_node_new(drawn, mask, inverted ? GSK_MASK_MODE_INVERTED_ALPHA : GSK_MASK_MODE_ALPHA);
		gtk_snapshot_append_node(snapshot, masked);
		gsk_render_node_unref(masked);
	} else if (drawn && inverted) {
		gtk_snapshot_append_node(snapshot, drawn);
	}
	g_clear_pointer(&drawn, gsk_render_node_unref);
	g_clear_pointer(&mask, gsk_render_node_unref);
	return _INTPTR(snapshot);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1clipRect(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jfloat left, jfloat top, jfloat right, jfloat bottom)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	gtk_snapshot_push_clip(snapshot, &GRAPHENE_RECT_INIT(left, top, right - left, bottom - top));
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1pop(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jint count)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	while (count--)
		gtk_snapshot_pop(snapshot);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1drawRenderNode(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong node_ptr)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	GskRenderNode *node = _PTR(node_ptr);
	gtk_snapshot_append_node(snapshot, node);
}

JNIEXPORT void JNICALL Java_android_atl_GskCanvas_native_1clipPath(JNIEnv *env, jclass this_class, jlong snapshot_ptr, jlong path_ptr, jint fill_rule)
{
	GdkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	GskPath *path = _PTR(path_ptr);
	gtk_snapshot_push_fill(snapshot, path, fill_rule);
}
