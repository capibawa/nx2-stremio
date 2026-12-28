#include "../defines.h"
#include "../util.h"
#include "AndroidShader.h"

#include "../generated_headers/android_graphics_Shader.h"

/* GSK treats a plain matrix as 3D, which the cairo renderer can't draw (it fills the node with pink) */
GskTransform *android_matrix_to_transform(const graphene_matrix_t *matrix)
{
	double xx, yx, xy, yy, x0, y0;
	if (graphene_matrix_to_2d(matrix, &xx, &yx, &xy, &yy, &x0, &y0))
		return gsk_transform_matrix_2d(NULL, xx, yx, xy, yy, x0, y0);
	return gsk_transform_matrix(NULL, matrix);
}

static void shader_clear(gpointer data)
{
	struct AndroidShader *shader = data;
	g_free(shader->stops);
	g_clear_object(&shader->texture);
	gsk_transform_unref(shader->local_matrix);
}

void android_shader_unref(struct AndroidShader *shader)
{
	g_rc_box_release_full(shader, shader_clear);
}

/* Draws the shader over bounds. Not supported: mirrored tiles are drawn as repeated ones,
 * DECAL gradients as clamped ones, and the edge of a clamped bitmap isn't extended. */
void android_shader_append(struct AndroidShader *shader, GtkSnapshot *snapshot, const graphene_rect_t *bounds)
{
	graphene_rect_t local = *bounds;
	const float *g = shader->geometry;
	gboolean repeat = shader->tile_mode_x == TILE_MODE_REPEAT || shader->tile_mode_x == TILE_MODE_MIRROR;

	gtk_snapshot_save(snapshot);
	if (shader->local_matrix) {
		GskTransform *inverse = gsk_transform_invert(gsk_transform_ref(shader->local_matrix));
		if (!inverse) { /* nothing is visible through a matrix without an area */
			gtk_snapshot_restore(snapshot);
			return;
		}
		gsk_transform_transform_bounds(inverse, bounds, &local);
		gsk_transform_unref(inverse);
		gtk_snapshot_transform(snapshot, shader->local_matrix);
	}
	switch (shader->type) {
		case SHADER_LINEAR: {
			graphene_point_t start = GRAPHENE_POINT_INIT(g[0], g[1]);
			graphene_point_t end = GRAPHENE_POINT_INIT(g[2], g[3]);
			if (graphene_point_equal(&start, &end))
				gtk_snapshot_append_color(snapshot, &shader->stops[shader->n_stops - 1].color, &local);
			else if (repeat)
				gtk_snapshot_append_repeating_linear_gradient(snapshot, &local, &start, &end, shader->stops, shader->n_stops);
			else
				gtk_snapshot_append_linear_gradient(snapshot, &local, &start, &end, shader->stops, shader->n_stops);
			break;
		}
		case SHADER_RADIAL: {
			graphene_point_t center = GRAPHENE_POINT_INIT(g[0], g[1]);
			if (repeat)
				gtk_snapshot_append_repeating_radial_gradient(snapshot, &local, &center, g[2], g[2], 0, 1, shader->stops, shader->n_stops);
			else
				gtk_snapshot_append_radial_gradient(snapshot, &local, &center, g[2], g[2], 0, 1, shader->stops, shader->n_stops);
			break;
		}
		case SHADER_SWEEP: /* GSK starts at the top, Android on the right */
			gtk_snapshot_append_conic_gradient(snapshot, &local, &GRAPHENE_POINT_INIT(g[0], g[1]), 90, shader->stops, shader->n_stops);
			break;
		case SHADER_BITMAP: {
			graphene_rect_t image = GRAPHENE_RECT_INIT(0, 0, gdk_texture_get_width(shader->texture), gdk_texture_get_height(shader->texture));
			gboolean repeat_y = shader->tile_mode_y == TILE_MODE_REPEAT || shader->tile_mode_y == TILE_MODE_MIRROR;
			if (repeat || repeat_y) {
				graphene_rect_t area = GRAPHENE_RECT_INIT(repeat ? local.origin.x : 0, repeat_y ? local.origin.y : 0, repeat ? local.size.width : image.size.width, repeat_y ? local.size.height : image.size.height);
				gtk_snapshot_push_repeat(snapshot, &area, &image);
			}
			gtk_snapshot_append_texture(snapshot, shader->texture, &image);
			if (repeat || repeat_y)
				gtk_snapshot_pop(snapshot);
			break;
		}
	}
	gtk_snapshot_restore(snapshot);
}

static void add_stop(struct AndroidShader *shader, float offset, jint rgb, float alpha)
{
	shader->stops[shader->n_stops++] = (GskColorStop){
		.offset = offset,
		.color = {
			.red = ((rgb >> 16) & 0xFF) / 255.f,
			.green = ((rgb >> 8) & 0xFF) / 255.f,
			.blue = (rgb & 0xFF) / 255.f,
			.alpha = alpha,
		},
	};
}

JNIEXPORT jlong JNICALL Java_android_graphics_Shader_native_1create_1gradient(JNIEnv *env, jclass clazz, jint type, jfloatArray geometry, jintArray colors, jfloatArray positions, jint tile_mode)
{
	int n = (*env)->GetArrayLength(env, colors);
	if (n < 2 || (positions && (*env)->GetArrayLength(env, positions) != n)) {
		(*env)->ThrowNew(env, (*env)->FindClass(env, "java/lang/IllegalArgumentException"), "a gradient needs at least 2 colors and as many positions");
		return 0;
	}
	struct AndroidShader *shader = g_rc_box_new0(struct AndroidShader);
	shader->type = type;
	shader->tile_mode_x = shader->tile_mode_y = tile_mode;
	(*env)->GetFloatArrayRegion(env, geometry, 0, (*env)->GetArrayLength(env, geometry), shader->geometry);
	shader->stops = g_new(GskColorStop, 2 * n);
	jint argb[n];
	jfloat offsets[n];
	(*env)->GetIntArrayRegion(env, colors, 0, n, argb);
	if (positions)
		(*env)->GetFloatArrayRegion(env, positions, 0, n, offsets);
	for (int i = 0; i < n; i++) {
		/* like Skia, keep the offsets between 0 and 1 and in ascending order; GSK refuses others */
		float offset = positions ? offsets[i] : i / (float)(n - 1);
		offset = CLAMP(offset, shader->n_stops ? shader->stops[shader->n_stops - 1].offset : 0, 1);
		float alpha = ((argb[i] >> 24) & 0xFF) / 255.f;
		/* Android blends colours weighted by their opacity, GTK's cairo renderer does not: there a
		 * transparent end would add its own colour on the way, so it gets the one it fades to. */
		if (alpha) {
			add_stop(shader, offset, argb[i], alpha);
			continue;
		}
		if (i > 0)
			add_stop(shader, offset, argb[i - 1], 0);
		if (i < n - 1)
			add_stop(shader, offset, argb[i + 1], 0);
	}
	return _INTPTR(shader);
}

JNIEXPORT jlong JNICALL Java_android_graphics_Shader_native_1create_1bitmap(JNIEnv *env, jclass clazz, jlong texture_ptr, jint tile_mode_x, jint tile_mode_y)
{
	struct AndroidShader *shader = g_rc_box_new0(struct AndroidShader);
	shader->type = SHADER_BITMAP;
	shader->texture = g_object_ref(GDK_TEXTURE(_PTR(texture_ptr)));
	shader->tile_mode_x = tile_mode_x;
	shader->tile_mode_y = tile_mode_y;
	return _INTPTR(shader);
}

JNIEXPORT void JNICALL Java_android_graphics_Shader_native_1set_1local_1matrix(JNIEnv *env, jclass clazz, jlong shader_ptr, jlong matrix_ptr)
{
	struct AndroidShader *shader = _PTR(shader_ptr);
	gsk_transform_unref(shader->local_matrix);
	shader->local_matrix = matrix_ptr ? android_matrix_to_transform(_PTR(matrix_ptr)) : NULL;
}

JNIEXPORT void JNICALL Java_android_graphics_Shader_native_1unref(JNIEnv *env, jclass clazz, jlong shader_ptr)
{
	release_on_main_thread((GDestroyNotify)android_shader_unref, _PTR(shader_ptr));
}
