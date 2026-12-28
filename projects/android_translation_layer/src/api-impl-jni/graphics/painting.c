/*
 * GTK's cairo renderer copies every picture out of its texture each time it is
 * drawn. Here a texture keeps a cairo surface over its own pixels. GTK has no
 * public way to do this, so the function is replaced in the node's class, whose
 * layout is private: painting_init() leaves GTK alone if it isn't the version
 * that this was written for.
 * Painting everything with several threads was tried and was no faster: cairo
 * allocates all the time, and musl's allocator lets one thread in at a time. Only
 * the longest loops over pixels are shared out, see in_rows().
 */
#include <cairo.h>
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>

#include "painting.h"

#define GTK_KNOWN(major, minor, micro) ((major) == 4 && (minor) == 24 && (micro) == 2)

/* gskrendernodeprivate.h, as far as it is used */
struct cairo_data {
	GdkColorState *color_state;
};
typedef void (*draw_fn)(GskRenderNode *node, cairo_t *cr, struct cairo_data *data);
struct node_class {
	GTypeClass parent_class;
	GskRenderNodeType node_type;
	void (*finalize)(GskRenderNode *node);
	draw_fn draw;
};

static draw_fn gtk_draw_texture, gtk_draw_text, gtk_draw_clip, gtk_draw_rounded_clip, gtk_draw_mask, gtk_draw_opacity, gtk_draw_color_matrix, gtk_draw_radial_gradient, gtk_draw_outset_shadow;

#define CAIRO_MAX_SIZE 16384

/*
 * A background that fills the screen is enlarged and begins to fade in one
 * picture of an animation. Three threads take about half the time for it.
 */
enum { HELPERS = 2, ROWS = 32, WORTH_IT = 256 * 1024 /* pixels */ };
struct rows {
	void (*paint)(gpointer data, int from, int to);
	gpointer data;
	int next, end; /* the rows that nobody has taken */
	int left; /* not painted yet */
	int users;
	GMutex lock;
	GCond painted;
};

static void leave_rows(struct rows *rows) /* locked */
{
	gboolean last = !--rows->users;
	g_mutex_unlock(&rows->lock);
	if (!last)
		return;
	g_mutex_clear(&rows->lock);
	g_cond_clear(&rows->painted);
	g_free(rows);
}

static void paint_rows(struct rows *rows) /* locked */
{
	while (rows->next < rows->end) {
		int from = rows->next, to = rows->next = MIN(from + ROWS, rows->end);
		g_mutex_unlock(&rows->lock);
		rows->paint(rows->data, from, to);
		g_mutex_lock(&rows->lock);
		rows->left -= to - from;
	}
	if (!rows->left)
		g_cond_signal(&rows->painted);
}

static void help(gpointer data, gpointer unused)
{
	struct rows *rows = data;
	g_mutex_lock(&rows->lock);
	paint_rows(rows);
	leave_rows(rows);
}

/* paint() for all rows from..end-1, in parts, on more than one thread if there are many pixels. A helper that comes late finds nothing left to do. */
static void in_rows(void (*paint)(gpointer data, int from, int to), gpointer data, int from, int end, int width)
{
	static GThreadPool *helpers;
	if ((gint64)(end - from) * width < WORTH_IT) {
		paint(data, from, end);
		return;
	}
	if (g_once_init_enter_pointer(&helpers)) {
		GError *error = NULL;
		GThreadPool *pool = g_thread_pool_new(help, NULL, HELPERS, TRUE, &error);
		if (error) {
			g_warning("painting: no thread to help: %s", error->message);
			g_error_free(error);
		}
		g_once_init_leave_pointer(&helpers, pool);
	}
	struct rows *rows = g_new0(struct rows, 1);
	*rows = (struct rows){ .paint = paint, .data = data, .next = from, .end = end, .left = end - from, .users = HELPERS + 1 };
	g_mutex_init(&rows->lock);
	g_cond_init(&rows->painted);
	for (int i = 0; i < HELPERS; i++)
		g_thread_pool_push(helpers, rows, NULL);
	g_mutex_lock(&rows->lock);
	paint_rows(rows);
	while (rows->left)
		g_cond_wait(&rows->painted, &rows->lock);
	leave_rows(rows);
}

/* how something lies on the pixels */
struct place {
	double scale_x, scale_y, x, y; /* x and y within one pixel */
	float left, top, width, height; /* the node's bounds */
};
struct kept_surface {
	cairo_surface_t *surface;
	GBytes *pixels;
	gboolean opaque;
	struct place last;
};
static GQuark surface_quark;
static GRecMutex surface_lock; /* bitmaps are drawn on any thread; letting go of a node can end its textures too */

/*
 * What was painted lately in the size it has on the screen. Without this a
 * background that fades was enlarged again for each frame, the glow behind the
 * settings computed again, with a square root for each pixel, and the edges of
 * the home page's big picture masked again.
 */
static struct painted {
	struct kept_surface *picture; /* one of these two */
	GskRenderNode *node;
	gboolean masks_only; /* what the node's masks leave over, without what is masked */
	struct place place;
	cairo_surface_t *surface;
	guint used;
} painted[128];
static gsize painted_bytes;
static guint painted_clock;
#define PAINTED_MAX (64 << 20) /* bytes: seven screens and more */

static void forget_painted(struct painted *old)
{
	GskRenderNode *node = old->node;

	painted_bytes -= (gsize)cairo_image_surface_get_stride(old->surface) * cairo_image_surface_get_height(old->surface);
	cairo_surface_destroy(old->surface);
	*old = (struct painted){};
	if (node)
		gsk_render_node_unref(node); /* comes back here if it was the last with some texture */
}

static struct painted *least_used(void)
{
	struct painted *entry = NULL;
	for (int i = 0; i < G_N_ELEMENTS(painted); i++)
		if (painted[i].surface && (!entry || painted[i].used < entry->used))
			entry = &painted[i];
	return entry;
}

/*
 * The memory of the large picture that was let go of last, for the next one.
 * New memory is slow: the system clears it first, on a PC page by page while
 * three threads wait for it.
 */
struct memory {
	gsize size;
	guchar pixels[] __attribute__((aligned(16)));
};
static struct memory *spare;
#define SPARE_MIN (1 << 20) /* bytes: smaller ones come from what the allocator has */

static void keep_memory(gpointer data)
{
	g_rec_mutex_lock(&surface_lock);
	struct memory *before = spare;
	spare = data;
	g_rec_mutex_unlock(&surface_lock);
	g_free(before);
}

/* With the lock held. empty: transparent, else with anything in it, to be painted all over. NULL if there is no memory. */
static cairo_surface_t *new_surface(cairo_format_t format, int width, int height, gboolean empty)
{
	static const cairo_user_data_key_t key;
	int stride = cairo_format_stride_for_width(format, width);
	gsize size = (gsize)stride * height;

	if (size < SPARE_MIN)
		return cairo_image_surface_create(format, width, height);
	struct memory *memory = spare;
	if (memory && memory->size >= size && memory->size / 2 <= size) {
		spare = NULL;
	} else {
		memory = g_try_malloc(sizeof(*memory) + size);
		if (!memory)
			return NULL;
		memory->size = size;
	}
	if (empty)
		memset(memory->pixels, 0, size);
	cairo_surface_t *surface = cairo_image_surface_create_for_data(memory->pixels, format, width, height, stride);
	cairo_surface_set_user_data(surface, &key, memory, keep_memory);
	return surface;
}

/* an entry with a surface, in place of what was not used for longest; NULL if it is too big to keep, or there is no memory */
static struct painted *new_painted(cairo_format_t format, int width, int height, gboolean empty)
{
	gsize bytes = (gsize)cairo_format_stride_for_width(format, width) * height;

	if (width <= 0 || height <= 0 || width > CAIRO_MAX_SIZE || height > CAIRO_MAX_SIZE || bytes > PAINTED_MAX / 4)
		return NULL;
	while (painted_bytes + bytes > PAINTED_MAX)
		forget_painted(least_used());
	struct painted *entry = NULL;
	for (int i = 0; i < G_N_ELEMENTS(painted) && !entry; i++)
		if (!painted[i].surface)
			entry = &painted[i];
	if (!entry)
		forget_painted(entry = least_used());
	entry->surface = new_surface(format, width, height, empty);
	if (!entry->surface)
		return NULL;
	painted_bytes += bytes;
	return entry;
}

static void kept_surface_free(gpointer data)
{
	struct kept_surface *kept = data;
	g_rec_mutex_lock(&surface_lock);
	for (int i = 0; i < G_N_ELEMENTS(painted); i++)
		if (painted[i].picture == kept)
			forget_painted(&painted[i]);
	g_rec_mutex_unlock(&surface_lock);
	cairo_surface_destroy(kept->surface);
	g_bytes_unref(kept->pixels);
	g_free(kept);
}

static gboolean is_opaque(const guchar *pixels, gsize stride, int width, int height)
{
	for (int y = 0; y < height; y++) {
		const guint32 *row = (const guint32 *)(pixels + y * stride);
		guint32 all = G_MAXUINT32;
		for (int x = 0; x < width; x++)
			all &= row[x];
		if (all >> 24 != 0xFF)
			return FALSE;
	}
	return TRUE;
}

/* belongs to the texture */
static struct kept_surface *texture_surface(GdkTexture *texture)
{
	struct kept_surface *kept = g_object_get_qdata(G_OBJECT(texture), surface_quark);
	if (kept)
		return kept;

	gsize stride;
	GdkTextureDownloader *downloader = gdk_texture_downloader_new(texture);
	gdk_texture_downloader_set_format(downloader, GDK_MEMORY_DEFAULT);
	kept = g_new0(struct kept_surface, 1);
	/* the layer's textures have this format already: no copy */
	kept->pixels = gdk_texture_downloader_download_bytes(downloader, &stride);
	gdk_texture_downloader_free(downloader);
	kept->opaque = is_opaque(g_bytes_get_data(kept->pixels, NULL), stride, gdk_texture_get_width(texture), gdk_texture_get_height(texture));
	kept->surface = cairo_image_surface_create_for_data((guchar *)g_bytes_get_data(kept->pixels, NULL), CAIRO_FORMAT_ARGB32,
	                                                    gdk_texture_get_width(texture), gdk_texture_get_height(texture), stride);
	if (g_object_replace_qdata(G_OBJECT(texture), surface_quark, NULL, kept, kept_surface_free, NULL))
		return kept;
	kept_surface_free(kept); /* another thread was faster */
	return g_object_get_qdata(G_OBJECT(texture), surface_quark);
}

void painting_prepare(GdkTexture *texture)
{
	if (surface_quark) /* else GTK draws */
		texture_surface(texture);
}

/* FALSE if it is turned, mirrored or for a window with a scale of its own */
static gboolean find_place(cairo_t *cr, const graphene_rect_t *bounds, struct place *place, cairo_matrix_t *to_pixels)
{
	double scale_x, scale_y, x = bounds->origin.x, y = bounds->origin.y;

	cairo_get_matrix(cr, to_pixels);
	cairo_surface_get_device_scale(cairo_get_group_target(cr), &scale_x, &scale_y);
	if (to_pixels->xy != 0 || to_pixels->yx != 0 || to_pixels->xx <= 0 || to_pixels->yy <= 0 || scale_x != 1 || scale_y != 1)
		return FALSE;
	cairo_matrix_transform_point(to_pixels, &x, &y);
	*place = (struct place){ to_pixels->xx, to_pixels->yy, round((x - floor(x)) * 256) / 256, round((y - floor(y)) * 256) / 256,
	                         bounds->origin.x, bounds->origin.y, bounds->size.width, bounds->size.height };
	/* from the node to the painted surface: whole pixels away from the window's */
	to_pixels->x0 -= floor(x);
	to_pixels->y0 -= floor(y);
	return TRUE;
}

static void set_painted_source(cairo_t *cr, struct painted *entry, const cairo_matrix_t *to_pixels, cairo_extend_t extend)
{
	cairo_pattern_t *pattern = cairo_pattern_create_for_surface(entry->surface);
	cairo_pattern_set_extend(pattern, extend);
	cairo_pattern_set_filter(pattern, CAIRO_FILTER_NEAREST);
	cairo_pattern_set_matrix(pattern, to_pixels);
	cairo_set_source(cr, pattern);
	cairo_pattern_destroy(pattern);
	entry->used = ++painted_clock;
}

struct fit {
	cairo_surface_t *picture;
	cairo_pattern_t *pattern; /* how the picture lies */
	cairo_surface_t *to;
	const cairo_matrix_t *to_pixels;
};

/* another surface over the same pixels: cairo's own are for one thread */
static cairo_surface_t *same_pixels(cairo_surface_t *surface)
{
	return cairo_image_surface_create_for_data(cairo_image_surface_get_data(surface), cairo_image_surface_get_format(surface),
	                                           cairo_image_surface_get_width(surface), cairo_image_surface_get_height(surface), cairo_image_surface_get_stride(surface));
}

static void fit_rows(gpointer data, int from, int to)
{
	struct fit *fit = data;
	cairo_surface_t *picture = same_pixels(fit->picture), *surface = same_pixels(fit->to);
	cairo_pattern_t *pattern = cairo_pattern_create_for_surface(picture);
	cairo_t *cr = cairo_create(surface);
	cairo_matrix_t matrix;

	cairo_pattern_get_matrix(fit->pattern, &matrix);
	cairo_pattern_set_matrix(pattern, &matrix);
	cairo_pattern_set_filter(pattern, cairo_pattern_get_filter(fit->pattern));
	cairo_pattern_set_extend(pattern, cairo_pattern_get_extend(fit->pattern));
	cairo_rectangle(cr, 0, from, cairo_image_surface_get_width(surface), to - from);
	cairo_clip(cr);
	cairo_set_matrix(cr, fit->to_pixels);
	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source(cr, pattern);
	cairo_paint(cr);
	cairo_destroy(cr);
	cairo_pattern_destroy(pattern);
	cairo_surface_destroy(surface);
	cairo_surface_destroy(picture);
}

/* the picture in the size of the screen, if it is drawn there for the second time, or at once */
static gboolean set_fitted_source(cairo_t *cr, struct kept_surface *kept, cairo_pattern_t *pattern, const graphene_rect_t *bounds, gboolean at_once)
{
	struct place place;
	cairo_matrix_t to_pixels;
	struct painted *found = NULL;

	if (!find_place(cr, bounds, &place, &to_pixels))
		return FALSE;
	if (place.width * place.scale_x == cairo_image_surface_get_width(kept->surface) && place.height * place.scale_y == cairo_image_surface_get_height(kept->surface))
		return FALSE;

	g_rec_mutex_lock(&surface_lock);
	for (int i = 0; i < G_N_ELEMENTS(painted) && !found; i++)
		if (painted[i].picture == kept && !memcmp(&painted[i].place, &place, sizeof(place)))
			found = &painted[i];
	if (!found && (at_once || !memcmp(&kept->last, &place, sizeof(place)))
	    && (found = new_painted(CAIRO_FORMAT_ARGB32, ceil(place.x + place.width * place.scale_x), ceil(place.y + place.height * place.scale_y), FALSE))) {
		found->picture = kept;
		found->place = place;
		struct fit fit = { kept->surface, pattern, found->surface, &to_pixels };
		in_rows(fit_rows, &fit, 0, cairo_image_surface_get_height(found->surface), cairo_image_surface_get_width(found->surface));
		cairo_surface_mark_dirty(found->surface);
	}
	kept->last = place;
	if (found)
		set_painted_source(cr, found, &to_pixels, CAIRO_EXTEND_PAD);
	g_rec_mutex_unlock(&surface_lock);
	return found != NULL;
}

static gboolean texture_known(GskRenderNode *node, struct cairo_data *data)
{
	GdkTexture *texture = gsk_texture_node_get_texture(node);

	return gdk_texture_get_width(texture) <= CAIRO_MAX_SIZE && gdk_texture_get_height(texture) <= CAIRO_MAX_SIZE && gsk_texture_node_get_snap(node) == GSK_RECT_SNAP_NONE && data->color_state == gdk_color_state_get_srgb();
}

static struct kept_surface *set_texture_source(GskRenderNode *node, cairo_t *cr, gboolean at_once)
{
	GdkTexture *texture = gsk_texture_node_get_texture(node);
	int width = gdk_texture_get_width(texture), height = gdk_texture_get_height(texture);
	graphene_rect_t bounds;
	cairo_matrix_t matrix;

	gsk_render_node_get_bounds(node, &bounds);
	struct kept_surface *kept = texture_surface(texture);
	cairo_pattern_t *pattern = cairo_pattern_create_for_surface(kept->surface);
	cairo_pattern_set_extend(pattern, CAIRO_EXTEND_PAD);
	cairo_matrix_init_scale(&matrix, width / bounds.size.width, height / bounds.size.height);
	cairo_matrix_translate(&matrix, -bounds.origin.x, -bounds.origin.y);
	cairo_pattern_set_filter(pattern, CAIRO_FILTER_BILINEAR);
	cairo_pattern_set_matrix(pattern, &matrix);
	/* cairo's own choice below 3/4 of the size is a slow filter over all pixels.
	 * Down to half the size the plain one, which Android uses, misses none either. */
	double sx = width / bounds.size.width, sy = height / bounds.size.height, zero = 0;
	cairo_device_to_user_distance(cr, &sx, &zero);
	zero = 0;
	cairo_device_to_user_distance(cr, &zero, &sy);
	if (fabs(sx) <= 2 && fabs(sy) <= 2)
		cairo_pattern_set_filter(pattern, CAIRO_FILTER_BILINEAR);
	if (!set_fitted_source(cr, kept, pattern, &bounds, at_once))
		cairo_set_source(cr, pattern);
	cairo_pattern_destroy(pattern);
	return kept;
}

static void draw_texture(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	graphene_rect_t bounds;

	if (!texture_known(node, data)) {
		gtk_draw_texture(node, cr, data);
		return;
	}
	gsk_render_node_get_bounds(node, &bounds);
	if (set_texture_source(node, cr, FALSE)->opaque)
		cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE); /* a copy: a third of the work of blending */
	cairo_rectangle(cr, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
	cairo_fill(cr);
}

static void draw_node(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	cairo_save(cr);
	((struct node_class *)((GTypeInstance *)node)->g_class)->draw(node, cr, data);
	cairo_restore(cr);
}

/*
 * Emoji are pictures in their font, and cairo reads each one from its PNG again
 * for every size it is drawn in. What grows or shrinks takes them from one size.
 */
static void draw_text(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	const double size = 2;
	graphene_rect_t bounds;
	struct place place;
	cairo_matrix_t matrix;

	gsk_render_node_get_bounds(node, &bounds);
	if (!gsk_text_node_has_color_glyphs(node) || !find_place(cr, &bounds, &place, &matrix) || (place.scale_x == 1 && place.scale_y == 1) || MAX(place.scale_x, place.scale_y) > size) {
		gtk_draw_text(node, cr, data);
		return;
	}
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ceil(bounds.size.width * size), ceil(bounds.size.height * size));
	cairo_t *large = cairo_create(surface);
	cairo_matrix_init(&matrix, size, 0, 0, size, -bounds.origin.x * size, -bounds.origin.y * size);
	cairo_set_matrix(large, &matrix);
	gtk_draw_text(node, large, data);
	cairo_destroy(large);
	cairo_pattern_t *pattern = cairo_pattern_create_for_surface(surface);
	cairo_pattern_set_filter(pattern, CAIRO_FILTER_BILINEAR);
	cairo_pattern_set_matrix(pattern, &matrix);
	cairo_set_source(cr, pattern);
	cairo_paint(cr);
	cairo_pattern_destroy(pattern);
	cairo_surface_destroy(surface);
}

static void rounded_corner(cairo_t *cr, double x, double y, const graphene_size_t *radius, double angle)
{
	cairo_matrix_t matrix;

	cairo_get_matrix(cr, &matrix);
	cairo_translate(cr, x, y);
	if (radius->width > 0 && radius->height > 0) {
		cairo_scale(cr, radius->width, radius->height);
		cairo_arc(cr, 0, 0, 1, angle, angle + G_PI_2);
	} else {
		cairo_line_to(cr, 0, 0);
	}
	cairo_set_matrix(cr, &matrix);
}

static void rounded_path(cairo_t *cr, const GskRoundedRect *rect)
{
	const graphene_size_t *corner = rect->corner;
	double left = rect->bounds.origin.x, top = rect->bounds.origin.y, right = left + rect->bounds.size.width, bottom = top + rect->bounds.size.height;

	cairo_new_path(cr);
	rounded_corner(cr, left + corner[GSK_CORNER_TOP_LEFT].width, top + corner[GSK_CORNER_TOP_LEFT].height, &corner[GSK_CORNER_TOP_LEFT], G_PI);
	rounded_corner(cr, right - corner[GSK_CORNER_TOP_RIGHT].width, top + corner[GSK_CORNER_TOP_RIGHT].height, &corner[GSK_CORNER_TOP_RIGHT], -G_PI_2);
	rounded_corner(cr, right - corner[GSK_CORNER_BOTTOM_RIGHT].width, bottom - corner[GSK_CORNER_BOTTOM_RIGHT].height, &corner[GSK_CORNER_BOTTOM_RIGHT], 0);
	rounded_corner(cr, left + corner[GSK_CORNER_BOTTOM_LEFT].width, bottom - corner[GSK_CORNER_BOTTOM_LEFT].height, &corner[GSK_CORNER_BOTTOM_LEFT], G_PI_2);
	cairo_close_path(cr);
}

/* to whole pixels, as Android does it */
static gboolean clip_as_node(GskRenderNode *node, cairo_t *cr)
{
	const graphene_rect_t *clip = gsk_clip_node_get_clip(node);
	double x1 = clip->origin.x, y1 = clip->origin.y, x2 = x1 + clip->size.width, y2 = y1 + clip->size.height;
	cairo_matrix_t matrix;

	cairo_get_matrix(cr, &matrix);
	if (gsk_clip_node_get_snap(node) != GSK_RECT_SNAP_NONE || matrix.xy != 0 || matrix.yx != 0)
		return FALSE;
	cairo_matrix_transform_point(&matrix, &x1, &y1);
	cairo_matrix_transform_point(&matrix, &x2, &y2);
	cairo_identity_matrix(cr);
	cairo_rectangle(cr, round(x1), round(y1), round(x2) - round(x1), round(y2) - round(y1));
	cairo_clip(cr);
	cairo_set_matrix(cr, &matrix);
	return TRUE;
}

static void draw_clipped(GskRenderNode *node, const GskRoundedRect *clip, cairo_t *cr, struct cairo_data *data);
static gboolean draw_shadow(GskRenderNode *node, const GskRoundedRect *clip, cairo_t *cr, struct cairo_data *data);

/* without those outside of what is being drawn; clip can be NULL */
static void draw_children(GskRenderNode *container, const GskRoundedRect *clip, cairo_t *cr, struct cairo_data *data)
{
	double left, top, right, bottom;

	cairo_clip_extents(cr, &left, &top, &right, &bottom);
	for (guint i = 0; i < gsk_container_node_get_n_children(container); i++) {
		GskRenderNode *child = gsk_container_node_get_child(container, i);
		graphene_rect_t b;
		gsk_render_node_get_bounds(child, &b);
		if (b.origin.x >= right || b.origin.y >= bottom || b.origin.x + b.size.width <= left || b.origin.y + b.size.height <= top)
			continue;
		if (clip)
			draw_clipped(child, clip, cr, data);
		else
			draw_node(child, cr, data);
	}
}

static void draw_container(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	draw_children(node, NULL, cr, data);
}

/* what is left by two clips of the same size, if one of them cuts off more of each corner */
static gboolean smaller_clip(const GskRoundedRect *a, const GskRoundedRect *b, GskRoundedRect *both)
{
	if (!graphene_rect_equal(&a->bounds, &b->bounds))
		return FALSE;
	*both = *a;
	for (int i = 0; i < 4; i++) {
		if (a->corner[i].width <= b->corner[i].width && a->corner[i].height <= b->corner[i].height)
			both->corner[i] = b->corner[i];
		else if (a->corner[i].width < b->corner[i].width || a->corner[i].height < b->corner[i].height)
			return FALSE;
	}
	return TRUE;
}

/*
 * A round clip costs a mask for each thing drawn in it, each letter of a text
 * too. So it is set only for what reaches over it, and a colour or picture of
 * its size is drawn in its shape at once.
 */
static void draw_clipped(GskRenderNode *node, const GskRoundedRect *clip, cairo_t *cr, struct cairo_data *data)
{
	GskRenderNodeType type = gsk_render_node_get_node_type(node);
	graphene_rect_t bounds;
	GskRoundedRect both;

	gsk_render_node_get_bounds(node, &bounds);
	if (gsk_rounded_rect_contains_rect(clip, &bounds)) {
		draw_node(node, cr, data);
		return;
	}
	if (type == GSK_CONTAINER_NODE) {
		draw_children(node, clip, cr, data);
		return;
	}
	if (type == GSK_CLIP_NODE) {
		cairo_save(cr);
		gboolean clipped = clip_as_node(node, cr);
		if (clipped)
			draw_clipped(gsk_clip_node_get_child(node), clip, cr, data);
		cairo_restore(cr);
		if (clipped)
			return;
	}
	if (type == GSK_OUTSET_SHADOW_NODE && draw_shadow(node, clip, cr, data))
		return;
	if (type == GSK_ROUNDED_CLIP_NODE && smaller_clip(gsk_rounded_clip_node_get_clip(node), clip, &both)) {
		draw_clipped(gsk_rounded_clip_node_get_child(node), &both, cr, data);
		return;
	}
	cairo_save(cr);
	rounded_path(cr, clip);
	if (type == GSK_COLOR_NODE && graphene_rect_equal(&bounds, &clip->bounds) && data->color_state == gdk_color_state_get_srgb()) {
		gdk_cairo_set_source_rgba(cr, gsk_color_node_get_color(node));
		cairo_fill(cr);
	} else if (type == GSK_TEXTURE_NODE && graphene_rect_equal(&bounds, &clip->bounds) && texture_known(node, data)) {
		if (set_texture_source(node, cr, FALSE)->opaque)
			cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
		cairo_fill(cr);
	} else {
		cairo_clip(cr);
		draw_node(node, cr, data);
	}
	cairo_restore(cr);
}

static void draw_clip(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	if (clip_as_node(node, cr))
		draw_node(gsk_clip_node_get_child(node), cr, data);
	else
		gtk_draw_clip(node, cr, data);
}

static void draw_rounded_clip(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	if (gsk_rounded_clip_node_get_snap(node) != GSK_RECT_SNAP_NONE) {
		gtk_draw_rounded_clip(node, cr, data);
		return;
	}
	draw_clipped(gsk_rounded_clip_node_get_child(node), gsk_rounded_clip_node_get_clip(node), cr, data);
}

/* FALSE if nothing of the node can be seen */
static gboolean clip_to_pixels(GskRenderNode *node, cairo_t *cr)
{
	graphene_rect_t b;
	double x1, y1, x2, y2;

	gsk_render_node_get_bounds(node, &b);
	x1 = b.origin.x, y1 = b.origin.y, x2 = x1 + b.size.width, y2 = y1 + b.size.height;
	cairo_user_to_device(cr, &x1, &y1);
	cairo_user_to_device(cr, &x2, &y2);
	double left = floor(MIN(x1, x2)), top = floor(MIN(y1, y2)), right = ceil(MAX(x1, x2)), bottom = ceil(MAX(y1, y2));
	cairo_save(cr);
	cairo_identity_matrix(cr);
	cairo_rectangle(cr, left, top, right - left, bottom - top);
	cairo_restore(cr); /* keeps the path */
	cairo_clip(cr);
	cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
	return x1 < x2 && y1 < y2;
}

static gboolean same_stops(const GskColorStop *stops, gsize n, const GskColorStop *others, gsize m)
{
	if (n != m)
		return FALSE;
	for (gsize i = 0; i < n; i++)
		if (stops[i].offset != others[i].offset || !gdk_rgba_equal(&stops[i].color, &others[i].color))
			return FALSE;
	return TRUE;
}

/* FALSE also for kinds of nodes that are not compared here */
static gboolean same_drawing(GskRenderNode *a, GskRenderNode *b)
{
	GskRenderNodeType type = gsk_render_node_get_node_type(a);
	graphene_rect_t bounds, other_bounds;
	gsize n, m;

	if (a == b)
		return TRUE;
	gsk_render_node_get_bounds(a, &bounds);
	gsk_render_node_get_bounds(b, &other_bounds);
	if (type != gsk_render_node_get_node_type(b) || !graphene_rect_equal(&bounds, &other_bounds))
		return FALSE;
	switch (type) {
		case GSK_CONTAINER_NODE:
			if (gsk_container_node_get_n_children(a) != gsk_container_node_get_n_children(b))
				return FALSE;
			for (guint i = 0; i < gsk_container_node_get_n_children(a); i++)
				if (!same_drawing(gsk_container_node_get_child(a, i), gsk_container_node_get_child(b, i)))
					return FALSE;
			return TRUE;
		case GSK_COLOR_NODE:
			return gdk_rgba_equal(gsk_color_node_get_color(a), gsk_color_node_get_color(b));
		case GSK_TEXTURE_NODE:
			return gsk_texture_node_get_texture(a) == gsk_texture_node_get_texture(b);
		case GSK_OPACITY_NODE:
			return gsk_opacity_node_get_opacity(a) == gsk_opacity_node_get_opacity(b) && same_drawing(gsk_opacity_node_get_child(a), gsk_opacity_node_get_child(b));
		case GSK_CLIP_NODE:
			return graphene_rect_equal(gsk_clip_node_get_clip(a), gsk_clip_node_get_clip(b)) && same_drawing(gsk_clip_node_get_child(a), gsk_clip_node_get_child(b));
		case GSK_TRANSFORM_NODE:
			return gsk_transform_equal(gsk_transform_node_get_transform(a), gsk_transform_node_get_transform(b)) && same_drawing(gsk_transform_node_get_child(a), gsk_transform_node_get_child(b));
		case GSK_MASK_NODE:
			return gsk_mask_node_get_mask_mode(a) == gsk_mask_node_get_mask_mode(b) && same_drawing(gsk_mask_node_get_mask(a), gsk_mask_node_get_mask(b)) && same_drawing(gsk_mask_node_get_source(a), gsk_mask_node_get_source(b));
		case GSK_LINEAR_GRADIENT_NODE: {
			const GskColorStop *stops = gsk_linear_gradient_node_get_color_stops(a, &n), *others = gsk_linear_gradient_node_get_color_stops(b, &m);
			return same_stops(stops, n, others, m) && graphene_point_equal(gsk_linear_gradient_node_get_start(a), gsk_linear_gradient_node_get_start(b)) && graphene_point_equal(gsk_linear_gradient_node_get_end(a), gsk_linear_gradient_node_get_end(b));
		}
		case GSK_RADIAL_GRADIENT_NODE: {
			const GskColorStop *stops = gsk_radial_gradient_node_get_color_stops(a, &n), *others = gsk_radial_gradient_node_get_color_stops(b, &m);
			return same_stops(stops, n, others, m) && graphene_point_equal(gsk_radial_gradient_node_get_center(a), gsk_radial_gradient_node_get_center(b))
			       && gsk_radial_gradient_node_get_hradius(a) == gsk_radial_gradient_node_get_hradius(b) && gsk_radial_gradient_node_get_vradius(a) == gsk_radial_gradient_node_get_vradius(b)
			       && gsk_radial_gradient_node_get_start(a) == gsk_radial_gradient_node_get_start(b) && gsk_radial_gradient_node_get_end(a) == gsk_radial_gradient_node_get_end(b);
		}
		default:
			return FALSE;
	}
}

static gboolean is_alpha_mask(GskRenderNode *node)
{
	if (gsk_render_node_get_node_type(node) != GSK_MASK_NODE)
		return FALSE;
	GskMaskMode mode = gsk_mask_node_get_mask_mode(node);
	return mode == GSK_MASK_MODE_ALPHA || mode == GSK_MASK_MODE_INVERTED_ALPHA;
}

/* the same masks, one around the other, whatever is masked */
static gboolean same_masks(GskRenderNode *a, GskRenderNode *b)
{
	graphene_rect_t bounds, other_bounds;

	while (is_alpha_mask(a) && is_alpha_mask(b)) {
		gsk_render_node_get_bounds(a, &bounds);
		gsk_render_node_get_bounds(b, &other_bounds);
		if (gsk_mask_node_get_mask_mode(a) != gsk_mask_node_get_mask_mode(b) || !graphene_rect_equal(&bounds, &other_bounds) || !same_drawing(gsk_mask_node_get_mask(a), gsk_mask_node_get_mask(b)))
			return FALSE;
		a = gsk_mask_node_get_source(a);
		b = gsk_mask_node_get_source(b);
	}
	return !is_alpha_mask(a) && !is_alpha_mask(b);
}

/* half transparent pictures inside */
static gboolean fades(GskRenderNode *node)
{
	switch (gsk_render_node_get_node_type(node)) {
		case GSK_MASK_NODE:
			return fades(gsk_mask_node_get_source(node));
		case GSK_CLIP_NODE:
			return fades(gsk_clip_node_get_child(node));
		case GSK_TRANSFORM_NODE:
			return fades(gsk_transform_node_get_child(node));
		case GSK_CONTAINER_NODE:
			for (guint i = 0; i < gsk_container_node_get_n_children(node); i++)
				if (fades(gsk_container_node_get_child(node, i)))
					return TRUE;
			return FALSE;
		case GSK_OPACITY_NODE:
			return gsk_render_node_get_node_type(gsk_opacity_node_get_child(node)) == GSK_TEXTURE_NODE;
		default:
			return FALSE;
	}
}

/* The masked pictures drawn last: what comes a second time at its place is kept from then on. */
static struct seen {
	GskRenderNode *node;
	struct place place;
} seen[8];
static guint seen_next;

/* with the lock held */
static gboolean seen_before(GskRenderNode *node, const struct place *place, gboolean masks_only)
{
	if (masks_only && fades(node))
		return TRUE; /* it comes again with the next frame */
	for (int i = 0; i < G_N_ELEMENTS(seen); i++)
		if (seen[i].node && !memcmp(&seen[i].place, place, sizeof(*place)) && (masks_only ? same_masks : same_drawing)(seen[i].node, node))
			return TRUE;
	return FALSE;
}

static void draw_masked(GskRenderNode *node, cairo_t *cr, struct cairo_data *data);
static void draw_behind(GskRenderNode *node, cairo_t *cr, cairo_pattern_t *masks, struct cairo_data *data);
static void keep_masks(GskRenderNode *node, cairo_surface_t *left, const cairo_matrix_t *to_pixels, struct cairo_data *data);

/* the node, or its masks, as painted once before; NULL if it was never seen */
static cairo_pattern_t *painted_mask_node(GskRenderNode *node, const struct place *place, const cairo_matrix_t *to_pixels, gboolean masks_only, struct cairo_data *data)
{
	struct painted *found = NULL;
	cairo_surface_t *surface = NULL;
	gboolean fresh = FALSE;

	g_rec_mutex_lock(&surface_lock);
	for (int i = 0; i < G_N_ELEMENTS(painted) && !found; i++)
		if (painted[i].node && painted[i].masks_only == masks_only && !memcmp(&painted[i].place, place, sizeof(*place)) && (masks_only ? same_masks : same_drawing)(painted[i].node, node))
			found = &painted[i];
	if (!found && seen_before(node, place, masks_only)
	    && (found = new_painted(masks_only ? CAIRO_FORMAT_A8 : CAIRO_FORMAT_ARGB32, ceil(place->x + place->width * place->scale_x), ceil(place->y + place->height * place->scale_y), TRUE))) {
		found->node = gsk_render_node_ref(node);
		found->masks_only = masks_only;
		found->place = *place;
		fresh = TRUE;
	}
	if (found) {
		found->used = ++painted_clock;
		surface = cairo_surface_reference(found->surface);
	}
	g_rec_mutex_unlock(&surface_lock);
	if (!surface)
		return NULL;
	/* without the lock, which pictures inside take */
	if (fresh && masks_only) {
		keep_masks(node, surface, to_pixels, data);
	} else if (fresh) {
		cairo_t *cr = cairo_create(surface);
		cairo_set_matrix(cr, to_pixels);
		cairo_pattern_t *masks = painted_mask_node(node, place, to_pixels, TRUE, data);
		if (masks) {
			draw_behind(node, cr, masks, data);
			cairo_pattern_destroy(masks);
		} else {
			draw_masked(node, cr, data);
		}
		cairo_destroy(cr);
	}
	cairo_pattern_t *pattern = cairo_pattern_create_for_surface(surface);
	cairo_pattern_set_filter(pattern, CAIRO_FILTER_NEAREST);
	cairo_pattern_set_matrix(pattern, to_pixels);
	cairo_surface_destroy(surface);
	return pattern;
}

/* into an empty group: first what is masked, then away with what the mask hides */
static void draw_masked(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	GskRenderNode *source = gsk_mask_node_get_source(node), *mask = gsk_mask_node_get_mask(node);

	if (is_alpha_mask(source)) {
		cairo_save(cr);
		if (clip_to_pixels(source, cr))
			draw_masked(source, cr, data);
		cairo_restore(cr);
	} else {
		draw_node(source, cr, data);
	}
	cairo_push_group(cr);
	draw_node(mask, cr, data);
	cairo_pop_group_to_source(cr);
	cairo_set_operator(cr, gsk_mask_node_get_mask_mode(node) == GSK_MASK_MODE_ALPHA ? CAIRO_OPERATOR_DEST_IN : CAIRO_OPERATOR_DEST_OUT);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

/* a product of two channels, as pixman rounds it */
static inline guint8 by_255(guint16 product)
{
	product += 0x80;
	return (product + (product >> 8)) >> 8;
}

/* A gradient that runs straight down is the same all along a row, one that runs across all along a column: one pixel of it is enough. */
static void needed_size(GskRenderNode *mask, const cairo_matrix_t *to_pixels, int *width, int *height)
{
	graphene_rect_t bounds;
	if (gsk_render_node_get_node_type(mask) != GSK_LINEAR_GRADIENT_NODE)
		return;
	gsk_render_node_get_bounds(mask, &bounds);
	double left = bounds.origin.x, top = bounds.origin.y, right = left + bounds.size.width, bottom = top + bounds.size.height;
	cairo_matrix_transform_point(to_pixels, &left, &top);
	cairo_matrix_transform_point(to_pixels, &right, &bottom);
	if (left > 0 || top > 0 || right < *width || bottom < *height)
		return; /* it ends inside */
	const graphene_point_t *start = gsk_linear_gradient_node_get_start(mask), *end = gsk_linear_gradient_node_get_end(mask);
	if (start->x == end->x)
		*width = 1;
	else if (start->y == end->y)
		*height = 1;
}

/* What the masks leave over of anything. Pixman has no fast way from one surface of opacities to another. */
static void keep_masks(GskRenderNode *node, cairo_surface_t *left, const cairo_matrix_t *to_pixels, struct cairo_data *data)
{
	int width = cairo_image_surface_get_width(left), height = cairo_image_surface_get_height(left);
	int stride = cairo_image_surface_get_stride(left);
	guint8 *pixels = cairo_image_surface_get_data(left);

	guint8 *restrict row = g_malloc(width); /* of a mask */

	memset(pixels, 0xFF, (gsize)stride * height);
	for (; is_alpha_mask(node); node = gsk_mask_node_get_source(node)) {
		guint8 flip = gsk_mask_node_get_mask_mode(node) == GSK_MASK_MODE_ALPHA ? 0 : 0xFF;
		int across = width, down = height;
		needed_size(gsk_mask_node_get_mask(node), to_pixels, &across, &down);
		cairo_surface_t *mask = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, across, down);
		cairo_t *cr = cairo_create(mask);
		cairo_set_matrix(cr, to_pixels);
		draw_node(gsk_mask_node_get_mask(node), cr, data);
		cairo_destroy(cr);
		cairo_surface_flush(mask);
		for (int y = 0; y < height; y++) {
			guint8 *restrict to = pixels + (gsize)y * stride;
			if (y < down) {
				const guint32 *from = (const guint32 *)(cairo_image_surface_get_data(mask) + (gsize)y * cairo_image_surface_get_stride(mask));
				for (int x = 0; x < across; x++)
					row[x] = (from[x] >> 24) ^ flip;
				if (across < width)
					memset(row, row[0], width);
			}
			for (int x = 0; x < width; x++)
				to[x] = by_255(to[x] * row[x]);
		}
		cairo_surface_destroy(mask);
	}
	g_free(row);
	cairo_surface_mark_dirty(left);
}

/* what is inside all the masks */
static void draw_unmasked(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	GskRenderNode *source = gsk_mask_node_get_source(node);

	if (!is_alpha_mask(source)) {
		draw_node(source, cr, data);
		return;
	}
	cairo_save(cr);
	if (clip_to_pixels(source, cr))
		draw_unmasked(source, cr, data);
	cairo_restore(cr);
}

/* a picture in the size of the screen: its pixel (x, y) belongs to the target's (0, 0) */
struct layer {
	cairo_pattern_t *pattern;
	const guint8 *pixels;
	int stride, x, y, width, height;
	guint8 weight;
};

/* FALSE if its pixels are not the target's */
static gboolean find_layer(cairo_t *cr, cairo_pattern_t *pattern, struct layer *layer)
{
	cairo_matrix_t to_user, matrix;
	cairo_surface_t *surface;
	double x, y;

	cairo_get_matrix(cr, &to_user);
	cairo_surface_get_device_offset(cairo_get_group_target(cr), &x, &y);
	cairo_pattern_get_matrix(pattern, &matrix);
	cairo_pattern_get_surface(pattern, &surface);
	if (cairo_matrix_invert(&to_user) != CAIRO_STATUS_SUCCESS)
		return FALSE;
	cairo_matrix_multiply(&matrix, &to_user, &matrix);
	x = matrix.x0 - x, y = matrix.y0 - y;
	if (fabs(matrix.xx - 1) > 1e-6 || fabs(matrix.yy - 1) > 1e-6 || matrix.xy != 0 || matrix.yx != 0 || fabs(x - round(x)) > 1. / 128 || fabs(y - round(y)) > 1. / 128)
		return FALSE;
	*layer = (struct layer){ pattern, cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface), round(x), round(y),
	                         cairo_image_surface_get_width(surface), cairo_image_surface_get_height(surface) };
	return TRUE;
}

static const guint8 *pixels_at(const struct layer *layer, int x, int y, int bytes)
{
	return layer->pixels + (gsize)(y + layer->y) * layer->stride + (x + layer->x) * bytes;
}

/* n pixels from the target's (x, y) on; the pictures are opaque, and their weights together at most 255 */
static void fade_row(guint8 *restrict to, const struct layer *mask, const struct layer *pictures, int count, int x, int y, int n)
{
	enum { PART = 256 }; /* small loops over single bytes are what compilers turn into vector instructions */
	const guint8 *restrict masks = pixels_at(mask, x, y, 1), *first = pixels_at(&pictures[0], x, y, 4), *second = pixels_at(&pictures[count > 1], x, y, 4);
	guint8 weight_first = pictures[0].weight, weight_second = count > 1 ? pictures[1].weight : 0, weight = 0;

	for (int i = 0; i < count; i++)
		weight += pictures[i].weight;

	for (int done = 0; done < n; done += PART) {
		int pixels = MIN(PART, n - done);
		guint32 shown[PART], covered[PART];
		guint8 *shown_bytes = (guint8 *)shown, *covered_bytes = (guint8 *)covered;
		guint16 sums[PART * 4];
		for (int i = 0; i < pixels * 4; i++)
			sums[i] = first[done * 4 + i] * weight_first + second[done * 4 + i] * weight_second;
		for (int j = 2; j < count; j++) {
			const guint8 *restrict from = pixels_at(&pictures[j], x + done, y, 4);
			guint8 share = pictures[j].weight;
			for (int i = 0; i < pixels * 4; i++)
				sums[i] += from[i] * share;
		}
		for (int i = 0; i < pixels; i++) {
			shown[i] = masks[done + i] * 0x01010101u;
			covered[i] = by_255(masks[done + i] * weight) * 0x01010101u;
		}
		for (int i = 0; i < pixels * 4; i++) {
			int at = done * 4 + i;
			to[at] = by_255(by_255(sums[i]) * shown_bytes[i]) + by_255(to[at] * (guint8)~covered_bytes[i]);
		}
	}
}

struct fade {
	guint8 *to; /* the target's first pixel */
	int stride, x, width;
	const struct layer *mask, *pictures;
	int count;
};

static void fade_rows(gpointer data, int from, int to)
{
	struct fade *fade = data;
	for (int y = from; y < to; y++)
		fade_row(fade->to + (gsize)y * fade->stride + fade->x * 4, fade->mask, fade->pictures, fade->count, fade->x, y, fade->width);
}

/* Pictures that fade into each other behind masks, or one alone, in one go over the pixels: the home page's background, while the rows move too.
 * There are more than two when the next one comes before the last fade is over. FALSE for anything else. */
static gboolean draw_fade(GskRenderNode *node, cairo_t *cr, cairo_pattern_t *masks, struct cairo_data *data)
{
	cairo_surface_t *target = cairo_get_group_target(cr);
	struct layer mask, layers[8];
	graphene_rect_t bounds, other_bounds;
	guint n = 0, count;
	gboolean fits = TRUE, among;

	while (is_alpha_mask(node)) {
		node = gsk_mask_node_get_source(node);
		if (is_alpha_mask(node) && !clip_to_pixels(node, cr))
			return TRUE;
	}
	while (gsk_render_node_get_node_type(node) == GSK_CLIP_NODE) {
		if (!clip_as_node(node, cr))
			return FALSE;
		node = gsk_clip_node_get_child(node);
	}
	among = gsk_render_node_get_node_type(node) == GSK_CONTAINER_NODE;
	count = among ? gsk_container_node_get_n_children(node) : 1;
	if (cairo_surface_get_type(target) != CAIRO_SURFACE_TYPE_IMAGE || cairo_image_surface_get_format(target) != CAIRO_FORMAT_ARGB32
	    || !count || count > G_N_ELEMENTS(layers) || !find_layer(cr, masks, &mask))
		return FALSE;
	gsk_render_node_get_bounds(among ? gsk_container_node_get_child(node, 0) : node, &bounds);
	cairo_rectangle(cr, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
	cairo_clip(cr); /* not to whole pixels: then it is no list of rectangles any more */
	while (fits && n < count) {
		GskRenderNode *child = among ? gsk_container_node_get_child(node, n) : node;
		double opacity = 1;
		if (gsk_render_node_get_node_type(child) == GSK_OPACITY_NODE) {
			opacity = gsk_opacity_node_get_opacity(child);
			child = gsk_opacity_node_get_child(child);
		}
		gsk_render_node_get_bounds(child, &other_bounds);
		if (gsk_render_node_get_node_type(child) != GSK_TEXTURE_NODE || !texture_known(child, data) || !graphene_rect_equal(&bounds, &other_bounds))
			break;
		fits = set_texture_source(child, cr, TRUE)->opaque && find_layer(cr, cairo_get_source(cr), &layers[n]);
		cairo_pattern_reference(cairo_get_source(cr));
		layers[n].pattern = cairo_get_source(cr);
		layers[n++].weight = round(opacity * 0xFF);
	}
	for (int i = n - 1, left = 0xFF; i >= 0; i--) { /* what is above covers it */
		layers[i].weight = by_255(layers[i].weight * left);
		left -= layers[i].weight;
	}

	double left, top;
	cairo_surface_get_device_offset(target, &left, &top);
	cairo_save(cr);
	cairo_identity_matrix(cr);
	cairo_rectangle_list_t *parts = cairo_copy_clip_rectangle_list(cr);
	cairo_restore(cr);
	fits = fits && n == count && parts->status == CAIRO_STATUS_SUCCESS;
	for (int i = 0; fits && i < parts->num_rectangles; i++) {
		cairo_rectangle_t *part = &parts->rectangles[i];
		part->x += left, part->y += top;
		fits = part->x == floor(part->x) && part->y == floor(part->y) && part->width == floor(part->width) && part->height == floor(part->height);
		for (int j = 0; j <= n; j++) {
			const struct layer *layer = j < n ? &layers[j] : &mask;
			fits = fits && part->x + layer->x >= 0 && part->y + layer->y >= 0 && part->x + part->width + layer->x <= layer->width && part->y + part->height + layer->y <= layer->height;
		}
	}
	if (fits) {
		cairo_surface_flush(target);
		for (int i = 0; i < parts->num_rectangles; i++) {
			cairo_rectangle_t *part = &parts->rectangles[i];
			struct fade fade = { cairo_image_surface_get_data(target), cairo_image_surface_get_stride(target), part->x, part->width, &mask, layers, n };
			in_rows(fade_rows, &fade, part->y, part->y + part->height, part->width);
		}
		cairo_surface_mark_dirty(target);
	}
	cairo_rectangle_list_destroy(parts);
	while (n)
		cairo_pattern_destroy(layers[--n].pattern);
	return fits;
}

/* what the node's masks, which are painted already, are around */
static void draw_behind(GskRenderNode *node, cairo_t *cr, cairo_pattern_t *masks, struct cairo_data *data)
{
	cairo_save(cr);
	gboolean drawn = draw_fade(node, cr, masks, data);
	cairo_restore(cr);
	if (drawn)
		return;
	cairo_push_group(cr);
	draw_unmasked(node, cr, data);
	cairo_pop_group_to_source(cr);
	cairo_mask(cr, masks);
}

/* GTK inverts a mask with several calls for each pixel, and gives each of two
 * masks around one picture a group of its own. */
static void draw_mask(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	if (!is_alpha_mask(node)) {
		gtk_draw_mask(node, cr, data);
		return;
	}
	if (!clip_to_pixels(node, cr))
		return;

	graphene_rect_t bounds;
	struct place place;
	cairo_matrix_t to_pixels;
	cairo_pattern_t *whole = NULL, *masks = NULL;
	gsk_render_node_get_bounds(node, &bounds);
	if (data->color_state == gdk_color_state_get_srgb() && find_place(cr, &bounds, &place, &to_pixels)) {
		whole = painted_mask_node(node, &place, &to_pixels, FALSE, data);
		if (!whole)
			masks = painted_mask_node(node, &place, &to_pixels, TRUE, data);
		if (!whole) {
			g_rec_mutex_lock(&surface_lock);
			struct seen *last = &seen[seen_next++ % G_N_ELEMENTS(seen)];
			GskRenderNode *before = last->node;
			*last = (struct seen){ gsk_render_node_ref(node), place };
			if (before)
				gsk_render_node_unref(before);
			g_rec_mutex_unlock(&surface_lock);
		}
	}
	if (whole) {
		cairo_set_source(cr, whole);
		cairo_paint(cr);
		cairo_pattern_destroy(whole);
		return;
	}
	if (masks) {
		draw_behind(node, cr, masks, data);
		cairo_pattern_destroy(masks);
		return;
	}
	cairo_push_group(cr);
	draw_masked(node, cr, data);
	cairo_pop_group_to_source(cr);
	cairo_paint(cr);
}

/* a lone picture or colour needs no group to be drawn half transparent */
static void draw_opacity(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	GskRenderNode *child = gsk_opacity_node_get_child(node);
	double opacity = gsk_opacity_node_get_opacity(node);
	GskRenderNodeType type = gsk_render_node_get_node_type(child);
	graphene_rect_t bounds;

	if (type == GSK_TEXTURE_NODE && texture_known(child, data)) {
		/* Pixman has no fast way to enlarge something half transparent: in two steps even once is cheaper. */
		set_texture_source(child, cr, TRUE);
	} else if (type == GSK_COLOR_NODE && data->color_state == gdk_color_state_get_srgb()) {
		const GdkRGBA *color = gsk_color_node_get_color(child);
		cairo_set_source_rgba(cr, color->red, color->green, color->blue, color->alpha);
	} else {
		gtk_draw_opacity(node, cr, data);
		return;
	}
	gsk_render_node_get_bounds(child, &bounds);
	cairo_rectangle(cr, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
	cairo_clip(cr);
	/* Into an empty group cairo would copy it, and pixman has no fast way to copy half transparent. */
	cairo_surface_mark_dirty(cairo_get_group_target(cr));
	cairo_paint_with_alpha(cr, opacity);
}

/* TRUE if the colour filter gives everything one colour and keeps only its opacity (push_paint_effects()) */
static gboolean is_tint(GskRenderNode *node, float offset[4], float *alpha)
{
	float matrix[16];

	graphene_matrix_to_float(gsk_color_matrix_node_get_color_matrix(node), matrix);
	graphene_vec4_to_float(gsk_color_matrix_node_get_color_offset(node), offset);
	for (int i = 0; i < 15; i++)
		if (matrix[i] != 0)
			return FALSE;
	*alpha = matrix[15];
	return offset[3] == 0;
}

/* icons mostly: GTK computes their colours with several calls for each pixel */
static void draw_color_matrix(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	GskRenderNode *child = gsk_color_matrix_node_get_child(node);
	cairo_pattern_t *shape;
	float color[4], alpha;

	if (data->color_state != gdk_color_state_get_srgb() || !is_tint(node, color, &alpha)) {
		gtk_draw_color_matrix(node, cr, data);
		return;
	}
	if (gsk_render_node_get_node_type(child) == GSK_TEXTURE_NODE && texture_known(child, data)) {
		graphene_rect_t bounds;
		gsk_render_node_get_bounds(child, &bounds);
		cairo_rectangle(cr, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
		cairo_clip(cr);
		set_texture_source(child, cr, FALSE);
		shape = cairo_pattern_reference(cairo_get_source(cr));
	} else {
		if (!clip_to_pixels(node, cr))
			return;
		cairo_push_group(cr);
		draw_node(child, cr, data);
		shape = cairo_pop_group(cr);
	}
	cairo_set_source_rgba(cr, color[0], color[1], color[2], alpha);
	cairo_mask(cr, shape);
	cairo_pattern_destroy(shape);
}

static void draw_radial_gradient(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	graphene_rect_t bounds;
	struct place place;
	cairo_matrix_t to_pixels;
	struct painted *found = NULL;

	gsk_render_node_get_bounds(node, &bounds);
	if (gsk_radial_gradient_node_get_snap(node) != GSK_RECT_SNAP_NONE || data->color_state != gdk_color_state_get_srgb() || !find_place(cr, &bounds, &place, &to_pixels)) {
		gtk_draw_radial_gradient(node, cr, data);
		return;
	}
	g_rec_mutex_lock(&surface_lock);
	for (int i = 0; i < G_N_ELEMENTS(painted) && !found; i++)
		if (painted[i].node && !memcmp(&painted[i].place, &place, sizeof(place)) && same_drawing(painted[i].node, node))
			found = &painted[i];
	if (!found && (found = new_painted(CAIRO_FORMAT_ARGB32, ceil(place.x + place.width * place.scale_x), ceil(place.y + place.height * place.scale_y), TRUE))) {
		found->node = gsk_render_node_ref(node);
		found->place = place;
		cairo_t *whole = cairo_create(found->surface);
		cairo_set_matrix(whole, &to_pixels);
		gtk_draw_radial_gradient(node, whole, data);
		cairo_destroy(whole);
	}
	if (found)
		set_painted_source(cr, found, &to_pixels, CAIRO_EXTEND_NONE);
	g_rec_mutex_unlock(&surface_lock);
	if (found) {
		cairo_paint(cr);
	} else {
		gtk_draw_radial_gradient(node, cr, data);
	}
}

/* what is left of a blurred edge's shadow so many sigmas beyond it, or (negative) within: erfc(sigmas / sqrt(2)) / 2, which takes longer than all else here */
static double beyond[2 * 4 * 32 + 2];
static double share_beyond(double sigmas)
{
	double place = (CLAMP(sigmas, -4, 4) + 4) * 32;
	int i = place;
	return beyond[i] + (place - i) * (beyond[i + 1] - beyond[i]);
}

/* how much of each pixel in a row or a column lies between two edges, blurred or (sigma 0) sharp */
static void cover(double *share, int n, double from, double to, double sigma)
{
	for (int i = 0; i < n; i++)
		share[i] = sigma ? share_beyond((i + 0.5 - to) / sigma) - share_beyond((i + 0.5 - from) / sigma)
		                 : MAX(0, MIN(i + 1, to) - MAX(i, from));
}

/* a box on the pixels, with the shares of each column and row */
struct box {
	double x1, y1, x2, y2, radius;
	double *column, *row;
};

/* how far a pixel is outside of the box; within it if the result is negative. FALSE if it isn't at a round corner */
static gboolean at_corner(const struct box *box, int x, int y, double *distance)
{
	double dx = MAX(box->x1 + box->radius - (x + 0.5), x + 0.5 - (box->x2 - box->radius));
	double dy = MAX(box->y1 + box->radius - (y + 0.5), y + 0.5 - (box->y2 - box->radius));
	*distance = sqrt(dx * dx + dy * dy) - box->radius;
	return box->radius > 0 && dx > 0 && dy > 0;
}

/* what is outside of the box goes away */
static void cut_to(const struct box *box, guint8 *pixels, int stride, int width, int height)
{
	cover(box->column, width, box->x1, box->x2, 0);
	cover(box->row, height, box->y1, box->y2, 0);
	for (int y = 0; y < height; y++, pixels += stride) {
		double inset = y > box->y1 + box->radius && y + 1 < box->y2 - box->radius ? 0 : box->radius;
		int whole_x1 = box->row[y] < 1 ? width : CLAMP(ceil(box->x1 + inset), 0, width), whole_x2 = CLAMP(floor(box->x2 - inset), whole_x1, width);
		for (int x = 0; x < width; x++) {
			if (x == whole_x1)
				x = whole_x2;
			if (x == width)
				break;
			double distance, covered = box->column[x] * box->row[y];
			if (at_corner(box, x, y, &distance))
				covered = CLAMP(0.5 - distance, 0, 1);
			pixels[x] = pixels[x] * covered + 0.5;
		}
	}
}

/* The last shadow's memory, with surface_lock. The allocator gives blocks as large as a poster's shadow back to the
 * system at once, which had to map and unmap one for nearly each shadow of each frame. */
static struct memory *mask_memory;

/*
 * The shadow of a box: a pixel's share is that of its row times that of its
 * column, at a round corner it depends on the distance. GTK blurs masks for nine
 * parts, whose edges lie between pixels if the box is enlarged: that took 32 ms
 * for the card of a chosen source. FALSE if this one is of a kind that is not
 * worked out here. clip: a round one around it, or NULL.
 */
static gboolean draw_shadow(GskRenderNode *node, const GskRoundedRect *clip, cairo_t *cr, struct cairo_data *data)
{
	const GskRoundedRect *outline = gsk_outset_shadow_node_get_outline(node);
	const GdkRGBA *color = gsk_outset_shadow_node_get_color(node);
	double spread = gsk_outset_shadow_node_get_spread(node), sigma = gsk_outset_shadow_node_get_blur_radius(node) / 2;
	double radius = outline->corner[0].width, shadow_radius = radius ? MAX(0, radius + spread) : 0;
	gboolean known = sigma > 0 && (shadow_radius <= sigma / 2 || shadow_radius >= 2 * sigma); /* else it is neither like a sharp corner nor like an edge */
	graphene_rect_t bounds;
	struct place place;
	cairo_matrix_t to_pixels;
	double x1, y1, x2, y2;

	for (int i = 0; i < 4; i++) {
		known = known && outline->corner[i].width == radius && outline->corner[i].height == radius;
		known = known && (!clip || (clip->corner[i].width == clip->corner[0].width && clip->corner[i].height == clip->corner[0].width));
	}
	gsk_render_node_get_bounds(node, &bounds);
	if (!known || data->color_state != gdk_color_state_get_srgb() || !find_place(cr, &bounds, &place, &to_pixels) || fabs(to_pixels.xx - to_pixels.yy) > 0.001)
		return FALSE;
	cairo_save(cr);
	cairo_rectangle(cr, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
	cairo_clip(cr);
	cairo_get_matrix(cr, &to_pixels);
	cairo_identity_matrix(cr);
	double scale = to_pixels.xx;
	struct box edge = {}; /* the round clip */
	if (clip) {
		edge.x1 = scale * clip->bounds.origin.x + to_pixels.x0, edge.x2 = edge.x1 + scale * clip->bounds.size.width;
		edge.y1 = scale * clip->bounds.origin.y + to_pixels.y0, edge.y2 = edge.y1 + scale * clip->bounds.size.height;
		edge.radius = scale * clip->corner[0].width;
		cairo_rectangle(cr, floor(edge.x1), floor(edge.y1), ceil(edge.x2) - floor(edge.x1), ceil(edge.y2) - floor(edge.y1));
		cairo_clip(cr);
	}
	cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
	int left = floor(x1), top = floor(y1), width = ceil(x2) - left, height = ceil(y2) - top;
	if (width <= 0 || height <= 0 || outline->bounds.size.width + 2 * spread <= 0 || outline->bounds.size.height + 2 * spread <= 0) {
		cairo_restore(cr);
		return TRUE;
	}
	cairo_translate(cr, left, top);

	double x = scale * outline->bounds.origin.x + to_pixels.x0 - left, y = scale * outline->bounds.origin.y + to_pixels.y0 - top;
	double *shares = g_new(double, 3 * (width + height));
	struct box box = { x, y, x + scale * outline->bounds.size.width, y + scale * outline->bounds.size.height, scale * radius, shares, shares + width };
	double dx = scale * gsk_outset_shadow_node_get_dx(node), dy = scale * gsk_outset_shadow_node_get_dy(node);
	shares += width + height;
	spread *= scale;
	sigma *= scale;
	struct box shadow = { box.x1 + dx - spread, box.y1 + dy - spread, box.x2 + dx + spread, box.y2 + dy + spread,
	                      shadow_radius * scale >= 2 * sigma ? shadow_radius * scale : 0, shares, shares + width };
	cover(box.column, width, box.x1, box.x2, 0);
	cover(box.row, height, box.y1, box.y2, 0);
	cover(shadow.column, width, shadow.x1, shadow.x2, sigma);
	cover(shadow.row, height, shadow.y1, shadow.y2, sigma);
	shares += width + height;
	edge = (struct box){ edge.x1 - left, edge.y1 - top, edge.x2 - left, edge.y2 - top, edge.radius, shares, shares + width };

	/* no shadow in the box: its whole pixels are left out, but for the round corners, those on its edges have a part of it */
	int hole_x1 = CLAMP(ceil(box.x1), 0, width), hole_x2 = CLAMP(floor(box.x2), hole_x1, width);
	int hole_y1 = CLAMP(ceil(box.y1 + box.radius), 0, height), hole_y2 = CLAMP(floor(box.y2 - box.radius), hole_y1, height);
	int middle_x1 = CLAMP(ceil(box.x1 + box.radius), 0, width), middle_x2 = CLAMP(floor(box.x2 - box.radius), middle_x1, width);
	int middle_y1 = CLAMP(ceil(box.y1), 0, hole_y1), middle_y2 = CLAMP(floor(box.y2), hole_y2, height);
	cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
	cairo_rectangle(cr, 0, 0, width, height);
	cairo_rectangle(cr, hole_x1, hole_y1, hole_x2 - hole_x1, hole_y2 - hole_y1);
	cairo_rectangle(cr, middle_x1, middle_y1, middle_x2 - middle_x1, hole_y1 - middle_y1);
	cairo_rectangle(cr, middle_x1, hole_y2, middle_x2 - middle_x1, middle_y2 - hole_y2);
	cairo_clip(cr);

	int stride = cairo_format_stride_for_width(CAIRO_FORMAT_A8, width);
	gsize size = (gsize)stride * height;
	g_rec_mutex_lock(&surface_lock);
	if (!mask_memory || mask_memory->size < size) {
		g_free(mask_memory);
		mask_memory = g_malloc(sizeof(*mask_memory) + size);
		mask_memory->size = size;
	}
	guint8 *pixels = mask_memory->pixels; /* what the clip above leaves out stays as it was */
	guint32 *above = g_new(guint32, 2 * width), *beside = above + width; /* for a row above the box, and for one through it */
	for (int x = 0; x < width; x++) {
		above[x] = shadow.column[x] * 0xFF00;
		beside[x] = shadow.column[x] * (1 - box.column[x]) * 0xFF00;
	}
	/* between the round corners */
	int from_x = MAX(box.x1 + box.radius, shadow.x1 + shadow.radius), to_x = MIN(width - 1, MIN(box.x2 - box.radius, shadow.x2 - shadow.radius));
	int from_y = MAX(box.y1 + box.radius, shadow.y1 + shadow.radius), to_y = MIN(box.y2 - box.radius, shadow.y2 - shadow.radius);
	for (int y = 0; y < height; y++, pixels += stride) {
		guint32 outside = shadow.row[y] * (1 - box.row[y]) * 0xFFFF, inside = shadow.row[y] * box.row[y] * 0xFFFF;
		gboolean in_hole = y >= hole_y1 && y < hole_y2, in_middle = !in_hole && y >= middle_y1 && y < middle_y2;
		int gap_x1 = in_hole ? hole_x1 : in_middle ? middle_x1 : width, gap_x2 = in_hole ? hole_x2 : in_middle ? middle_x2 : width;
		for (int x = 0; x < gap_x1; x++)
			pixels[x] = (above[x] * outside + beside[x] * inside + (1 << 23)) >> 24;
		for (int x = gap_x2; x < width; x++)
			pixels[x] = (above[x] * outside + beside[x] * inside + (1 << 23)) >> 24;
		if (!radius || (y > from_y && y < to_y))
			continue;
		for (int x = 0; x < width; x++) {
			if (x >= gap_x1 && x < gap_x2)
				x = gap_x2;
			if (x > from_x && x < to_x)
				x = to_x;
			if (x >= width)
				break;
			double distance, share = shadow.column[x] * shadow.row[y], covered = box.column[x] * box.row[y];
			if (at_corner(&box, x, y, &distance))
				covered = CLAMP(0.5 - distance, 0, 1);
			if (covered < 1 && at_corner(&shadow, x, y, &distance))
				share = share_beyond(distance / sigma);
			pixels[x] = share * (1 - covered) * 255 + 0.5;
		}
	}
	if (clip)
		cut_to(&edge, mask_memory->pixels, stride, width, height);
	cairo_surface_t *mask = cairo_image_surface_create_for_data(mask_memory->pixels, CAIRO_FORMAT_A8, width, height, stride);
	cairo_set_source_rgba(cr, color->red, color->green, color->blue, color->alpha);
	cairo_mask_surface(cr, mask, 0, 0);
	cairo_surface_destroy(mask);
	g_rec_mutex_unlock(&surface_lock);
	g_free(above);
	g_free(box.column);
	cairo_restore(cr);
	return TRUE;
}

static void draw_outset_shadow(GskRenderNode *node, cairo_t *cr, struct cairo_data *data)
{
	if (!draw_shadow(node, NULL, cr, data))
		gtk_draw_outset_shadow(node, cr, data);
}

static draw_fn replace_draw(GType type, draw_fn draw)
{
	struct node_class *class = g_type_class_ref(type);
	draw_fn old = class->draw;
	class->draw = draw;
	return old;
}

void painting_init(void)
{
	if (!GTK_KNOWN(gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version())) {
		g_warning("painting: GTK %u.%u.%u is not known here: pictures are drawn slowly", gtk_get_major_version(), gtk_get_minor_version(), gtk_get_micro_version());
		return;
	}
	surface_quark = g_quark_from_static_string("painting-surface");
	for (int i = 0; i < G_N_ELEMENTS(beyond); i++)
		beyond[i] = erfc((i / 32. - 4) / M_SQRT2) / 2;
	gtk_draw_texture = replace_draw(GSK_TYPE_TEXTURE_NODE, draw_texture);
	gtk_draw_text = replace_draw(GSK_TYPE_TEXT_NODE, draw_text);
	replace_draw(GSK_TYPE_CONTAINER_NODE, draw_container);
	gtk_draw_clip = replace_draw(GSK_TYPE_CLIP_NODE, draw_clip);
	gtk_draw_rounded_clip = replace_draw(GSK_TYPE_ROUNDED_CLIP_NODE, draw_rounded_clip);
	gtk_draw_mask = replace_draw(GSK_TYPE_MASK_NODE, draw_mask);
	gtk_draw_opacity = replace_draw(GSK_TYPE_OPACITY_NODE, draw_opacity);
	gtk_draw_color_matrix = replace_draw(GSK_TYPE_COLOR_MATRIX_NODE, draw_color_matrix);
	gtk_draw_radial_gradient = replace_draw(GSK_TYPE_RADIAL_GRADIENT_NODE, draw_radial_gradient);
	gtk_draw_outset_shadow = replace_draw(GSK_TYPE_OUTSET_SHADOW_NODE, draw_outset_shadow);
}
