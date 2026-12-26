/*
 * drawbench FILE.node N [tree]: paints a drawing saved by F12 (WrapperWidget.c)
 * N times as GTK's cairo renderer does, on this PC without the emulator, and says
 * how long that takes: all of it, and each kind of node with what is in it.
 * With PAINTING=1 as the layer does it (painting.c, copied next to this file).
 */
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>
#include "painting.c"
#ifndef W
#define W 1280
#define H 720
#endif

static double paint(GskRenderNode *node, int n)
{
	cairo_surface_t *screen = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
	gint64 start = g_get_monotonic_time();

	for (int i = 0; i < n; i++) {
		cairo_t *cr = cairo_create(screen);
		gsk_render_node_draw(node, cr);
		cairo_destroy(cr);
	}
	cairo_surface_flush(screen);
	double took = (g_get_monotonic_time() - start) / 1000.0 / n;
	if (getenv("OUT"))
		cairo_surface_write_to_png(screen, getenv("OUT"));
	cairo_surface_destroy(screen);
	return took;
}

struct cost { GskRenderNode *node; double ms; int depth; };
static GArray *costs;

static void walk(GskRenderNode *node, int depth)
{
	gsize count = 0;
	GskRenderNode **children = gsk_render_node_get_children(node, &count);
	struct cost cost = { node, count == 1 && gsk_render_node_get_node_type(node) == GSK_TRANSFORM_NODE ? 0 : paint(node, 5), depth };

	g_array_append_val(costs, cost);
	for (gsize i = 0; i < count; i++)
		walk(children[i], depth + 1);
}

static int dearest(const void *a, const void *b)
{
	double x = ((struct cost *)a)->ms, y = ((struct cost *)b)->ms;
	return x < y ? 1 : x > y ? -1 : 0;
}

int main(int argc, char **argv)
{
	char *text;
	gsize size;

	setenv("GDK_BACKEND", "broadway", 0);
	g_type_ensure(GTK_TYPE_WIDGET);
	if (getenv("PAINTING"))
		painting_init();
	if (!g_file_get_contents(argv[1], &text, &size, NULL))
		return 1;
	GBytes *bytes = g_bytes_new_take(text, size);
	GskRenderNode *node = gsk_render_node_deserialize(bytes, NULL, NULL);
	int n = atoi(argv[2]);
	paint(node, 2);
	printf("%s: %.2f ms\n", argv[1], paint(node, n));
	if (argc > 3) {
		costs = g_array_new(FALSE, FALSE, sizeof(struct cost));
		walk(node, 0);
		qsort(costs->data, costs->len, sizeof(struct cost), dearest);
		for (guint i = 0; i < MIN(costs->len, 40u); i++) {
			struct cost c = g_array_index(costs, struct cost, i);
			graphene_rect_t b;
			GEnumClass *types = g_type_class_ref(GSK_TYPE_RENDER_NODE_TYPE);
			gsk_render_node_get_bounds(c.node, &b);
			printf("%6.2f  %*s%s %.0f,%.0f %.0fx%.0f", c.ms, c.depth, "", g_enum_get_value(types, gsk_render_node_get_node_type(c.node))->value_nick, b.origin.x, b.origin.y, b.size.width, b.size.height);
			if (gsk_render_node_get_node_type(c.node) == GSK_TEXTURE_NODE) {
				GdkTexture *t = gsk_texture_node_get_texture(c.node);
				printf(" of %dx%d", gdk_texture_get_width(t), gdk_texture_get_height(t));
			}
			printf("\n");
		}
	}
	return 0;
}
