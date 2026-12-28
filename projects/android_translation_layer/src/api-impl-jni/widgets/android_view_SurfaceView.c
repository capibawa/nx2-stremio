#include <gtk/gtk.h>

#include "../defines.h"
#include "../util.h"

#include <gxhost.h>

#include "WrapperWidget.h"
#include "marshal.h"

#include "../generated_headers/android_view_SurfaceView.h"
#include "../generated_headers/android_view_View.h"
#include "android_view_SurfaceView.h"

G_DEFINE_TYPE(SurfaceViewWidget, surface_view_widget, GTK_TYPE_WIDGET)

struct surface_place *surface_place_ref(struct surface_place *place)
{
	g_atomic_int_inc(&place->refcount);
	return place;
}

void surface_place_unref(struct surface_place *place)
{
	if (g_atomic_int_dec_and_test(&place->refcount)) {
		g_mutex_clear(&place->lock);
		g_free(place);
	}
}

/* With the lock held: the screen's video is this one's from now on. */
static gboolean surface_place_take(struct surface_place *place)
{
	if (place->left >= place->right || place->top >= place->bottom)
		return FALSE;
	if (!place->shown)
		gx_picture_place(place->left, place->top, place->right, place->bottom);
	place->shown = TRUE;
	return TRUE;
}

gboolean surface_place_show(struct surface_place *place, const struct gx_picture *picture)
{
	gboolean here;

	g_mutex_lock(&place->lock);
	here = surface_place_take(place);
	if (here)
		gx_picture_show(picture);
	g_mutex_unlock(&place->lock);
	return here;
}

gboolean surface_place_show_decoded(struct surface_place *place, long decoder, int on_time)
{
	gboolean here;

	g_mutex_lock(&place->lock);
	here = surface_place_take(place);
	if (here)
		gx_video_show(decoder, on_time);
	g_mutex_unlock(&place->lock);
	return here;
}

struct over {
	struct surface_place *place;
	GdkTexture *texture;
};

static gboolean show_over(gpointer data)
{
	struct over *over = data;

	/* the surface may have gone meanwhile; only this thread writes what says so */
	if (over->place->widget && over->place->left < over->place->right) {
		GtkWidget *wrapper = gtk_widget_get_ancestor(GTK_WIDGET(over->place->widget), wrapper_widget_get_type());

		surface_view_widget_set_texture(over->place->widget, over->texture, FALSE);
		/* Compose draws the views inside it anew only when told so */
		J__View__propagateInvalidation(get_jni_env(), WRAPPER_WIDGET(wrapper)->jobj);
	} else {
		g_object_unref(over->texture);
	}
	surface_place_unref(over->place);
	g_free(over);
	return G_SOURCE_REMOVE;
}

gboolean surface_place_show_over(struct surface_place *place, GdkTexture *texture)
{
	struct over *over;
	gboolean here;

	g_mutex_lock(&place->lock);
	here = place->left < place->right && place->top < place->bottom;
	g_mutex_unlock(&place->lock);
	if (!here) {
		g_object_unref(texture);
		return FALSE;
	}
	over = g_new(struct over, 1);
	*over = (struct over){surface_place_ref(place), texture};
	g_idle_add_full(G_PRIORITY_DEFAULT, show_over, over, NULL);
	return TRUE;
}

static void surface_view_widget_init(SurfaceViewWidget *surface_view_widget)
{
	surface_view_widget->place = g_new0(struct surface_place, 1);
	surface_view_widget->place->refcount = 1;
	surface_view_widget->place->widget = surface_view_widget;
	g_mutex_init(&surface_view_widget->place->lock);
}

// resize signal copied from GtkDrawingArea
enum {
	RESIZE,
	LAST_SIGNAL
};

static guint signals[LAST_SIGNAL] = {
	0,
};

static void surface_view_widget_size_allocate(GtkWidget *widget, int width, int height, int baseline)
{
	g_signal_emit(widget, signals[RESIZE], 0, width, height);
	for (GtkWidget *child = gtk_widget_get_first_child(widget); child; child = gtk_widget_get_next_sibling(child)) {
		gtk_widget_size_allocate(child, &(GtkAllocation){.x = 0, .y = 0, .width = width, .height = height}, baseline);
	}
}

static void surface_view_widget_snapshot(GtkWidget *widget, GdkSnapshot *snapshot)
{
	SurfaceViewWidget *surface_view_widget = SURFACE_VIEW_WIDGET(widget);

	if (surface_view_widget->place->over && !surface_view_widget->texture)
		return; // the video below stays visible
#if (GTK_MAJOR_VERSION >= 4 && GTK_MINOR_VERSION >= 22)
	/* what is drawn without EGL is shown behind the window (gx_picture_show) */
	if (getenv("ATL_DIRECT_EGL") || !surface_view_widget->texture) {
		graphene_rect_t bounds = GRAPHENE_RECT_INIT(0, 0, gtk_widget_get_width(widget), gtk_widget_get_height(widget));
		/* the exact color doesn't really matter with GSK_PORTER_DUFF_CLEAR */
		GskRenderNode *hole = gsk_color_node_new(&(GdkRGBA){0, 0, 0, 0}, &bounds);
		GskRenderNode *mask = gsk_color_node_new(&(GdkRGBA){1, 1, 1, 1}, &bounds);
		GskRenderNode *holepunch = gsk_composite_node_new(hole, mask, GSK_PORTER_DUFF_CLEAR);
		gtk_snapshot_append_node(snapshot, holepunch);
		gsk_render_node_unref(holepunch);
		gsk_render_node_unref(mask);
		gsk_render_node_unref(hole);
		return;
	}
#endif
	if (surface_view_widget->texture) {
		graphene_rect_t bounds = GRAPHENE_RECT_INIT(0, 0, gtk_widget_get_width(widget), gtk_widget_get_height(widget));
		if (surface_view_widget->needs_flip) {
			gtk_snapshot_save(snapshot);
			gtk_snapshot_translate(snapshot, &GRAPHENE_POINT_INIT(0, gtk_widget_get_height(widget)));
			gtk_snapshot_scale(snapshot, 1, -1);
		}
		gtk_snapshot_append_texture(snapshot, surface_view_widget->texture, &bounds);
		if (surface_view_widget->needs_flip)
			gtk_snapshot_restore(snapshot);
	}
	if (surface_view_widget->frame_callback) {
		surface_view_widget->frame_callback(surface_view_widget);
		surface_view_widget->frame_callback = NULL;
	}
}

static void surface_view_widget_dispose(GObject *object)
{
	SurfaceViewWidget *surface_view_widget = SURFACE_VIEW_WIDGET(object);
	surface_view_widget->place->widget = NULL;
	if (surface_view_widget->texture) {
		g_object_unref(surface_view_widget->texture);
		surface_view_widget->texture = NULL;
	}
	G_OBJECT_CLASS(surface_view_widget_parent_class)->dispose(object);
}

static void surface_view_widget_finalize(GObject *object)
{
	surface_place_unref(SURFACE_VIEW_WIDGET(object)->place);
	G_OBJECT_CLASS(surface_view_widget_parent_class)->finalize(object);
}

static void surface_view_widget_class_init(SurfaceViewWidgetClass *class)
{
	GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(class);

	// resize signal copied from GtkDrawingArea
	widget_class->size_allocate = surface_view_widget_size_allocate;
	widget_class->snapshot = surface_view_widget_snapshot;
	G_OBJECT_CLASS(class)->dispose = surface_view_widget_dispose;
	G_OBJECT_CLASS(class)->finalize = surface_view_widget_finalize;

	signals[RESIZE] =
	    g_signal_new("resize",
	                 G_TYPE_FROM_CLASS(class),
	                 G_SIGNAL_RUN_LAST,
	                 G_STRUCT_OFFSET(GtkDrawingAreaClass, resize),
	                 NULL, NULL,
	                 g_cclosure_user_marshal_VOID__INT_INT,
	                 G_TYPE_NONE, 2, G_TYPE_INT, G_TYPE_INT);
	g_signal_set_va_marshaller(signals[RESIZE],
	                           G_TYPE_FROM_CLASS(class),
	                           g_cclosure_user_marshal_VOID__INT_INTv);
}

GtkWidget *surface_view_widget_new(void)
{
	return g_object_new(surface_view_widget_get_type(), NULL);
}

void surface_view_widget_set_texture(SurfaceViewWidget *surface_view_widget, GdkTexture *texture, gboolean needs_flip)
{
	if (surface_view_widget->texture)
		g_object_unref(surface_view_widget->texture);
	surface_view_widget->texture = texture;
	surface_view_widget->needs_flip = needs_flip;
	gtk_widget_queue_draw(GTK_WIDGET(surface_view_widget));
}

// ---

JNIEXPORT void JNICALL Java_android_view_SurfaceView_native_1setPlace(JNIEnv *env, jclass class, jlong widget, jint left, jint top, jint right, jint bottom)
{
	SurfaceViewWidget *surface_view_widget = SURFACE_VIEW_WIDGET(gtk_widget_get_first_child(GTK_WIDGET(_PTR(widget))));
	struct surface_place *place = surface_view_widget->place;

	g_mutex_lock(&place->lock);
	place->left = left;
	place->top = top;
	place->right = right;
	place->bottom = bottom;
	if (place->shown)
		gx_picture_place(left, top, right, bottom);
	if (left >= right || top >= bottom)
		place->shown = FALSE;
	g_mutex_unlock(&place->lock);
	if (place->over && left >= right && surface_view_widget->texture)
		surface_view_widget_set_texture(surface_view_widget, NULL, FALSE);
}

JNIEXPORT void JNICALL Java_android_view_SurfaceView_native_1setOver(JNIEnv *env, jclass class, jlong widget, jboolean over)
{
	g_atomic_int_set(&SURFACE_VIEW_WIDGET(gtk_widget_get_first_child(GTK_WIDGET(_PTR(widget))))->place->over, over);
}

JNIEXPORT jlong JNICALL Java_android_view_SurfaceView_native_1constructor(JNIEnv *env, jobject this, jobject context, jobject attrs)
{
	GtkWidget *wrapper = g_object_ref_sink(wrapper_widget_new());
	GtkWidget *dummy = surface_view_widget_new();
	gtk_widget_set_name(dummy, "dummy widget for SurfaceView");
	GtkWidget *graphics_offload = gtk_graphics_offload_new(dummy);
	wrapper_widget_set_child(WRAPPER_WIDGET(wrapper), graphics_offload);
	wrapper_widget_set_jobject(WRAPPER_WIDGET(wrapper), env, this);
	// TODO: is this correct for all usecases? how do we know when it's not?
	gtk_widget_set_hexpand(wrapper, true);
	gtk_widget_set_vexpand(wrapper, true);

	return _INTPTR(graphics_offload);
}

JNIEXPORT jlong JNICALL Java_android_view_SurfaceView_native_1createSnapshot(JNIEnv *env, jclass class)
{
	return _INTPTR(gtk_snapshot_new());
}

extern GtkWindow *window;

JNIEXPORT void JNICALL Java_android_view_SurfaceView_native_1postSnapshot(JNIEnv *env, jclass class, jlong surface_view, jlong snapshot_ptr)
{
	GtkWidget *view = GTK_WIDGET(_PTR(surface_view));
	SurfaceViewWidget *surface_view_widget = SURFACE_VIEW_WIDGET(gtk_widget_get_first_child(view));
	GtkSnapshot *snapshot = GTK_SNAPSHOT(_PTR(snapshot_ptr));
	static GType renderer_type = 0;
	if (!renderer_type) {
		// Use same renderer type as for onscreen rendering.
		GdkSurface *surface = gdk_surface_new_toplevel(gdk_display_get_default());
		GskRenderer *renderer = gsk_renderer_new_for_surface(surface);
		renderer_type = G_OBJECT_TYPE(renderer);
		gsk_renderer_unrealize(renderer);
		g_object_unref(renderer);
		gdk_surface_destroy(surface);
	}
	GskRenderer *renderer = g_object_new(renderer_type, NULL);
	gsk_renderer_realize(renderer, NULL, NULL);
	GskRenderNode *node = gtk_snapshot_free_to_node(snapshot);
	graphene_rect_t bounds = GRAPHENE_RECT_INIT(0, 0, gtk_widget_get_width(view), gtk_widget_get_height(view));
	GdkTexture *texture = gsk_renderer_render_texture(renderer, node, &bounds);
	gsk_render_node_unref(node);
	gsk_renderer_unrealize(renderer);
	g_object_unref(renderer);

	surface_view_widget_set_texture(surface_view_widget, texture, FALSE);
}
