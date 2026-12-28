#pragma once

#include <gsk/gsk.h>
#include <gtk/gtk.h>

/* android.graphics.Shader.TileMode */
enum android_tile_mode {
	TILE_MODE_CLAMP,
	TILE_MODE_MIRROR,
	TILE_MODE_REPEAT,
	TILE_MODE_DECAL,
};

/* keep in sync with android.graphics.Shader */
enum android_shader_type {
	SHADER_LINEAR = 0,
	SHADER_RADIAL = 1,
	SHADER_SWEEP = 2,
	SHADER_BITMAP = 3,
};

/* allocated with g_rc_box, referenced by the java Shader and by every AndroidPaint using it */
struct AndroidShader {
	enum android_shader_type type;
	float geometry[4];
	GskColorStop *stops;
	int n_stops;
	enum android_tile_mode tile_mode_x;
	enum android_tile_mode tile_mode_y;
	GdkTexture *texture;
	GskTransform *local_matrix;
};

void android_shader_unref(struct AndroidShader *shader);
void android_shader_append(struct AndroidShader *shader, GtkSnapshot *snapshot, const graphene_rect_t *bounds);
GskTransform *android_matrix_to_transform(const graphene_matrix_t *matrix);
