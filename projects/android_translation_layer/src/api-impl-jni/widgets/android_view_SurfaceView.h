#include <gtk/gtk.h>

G_DECLARE_FINAL_TYPE(SurfaceViewWidget, surface_view_widget, SURFACE_VIEW, WIDGET, GtkWidget)

/* Where a SurfaceView is on the screen, for the threads that draw there. It
 * outlives the view as long as one of them has it. */
struct surface_place {
	int refcount;
	GMutex lock;
	int left, top, right, bottom;   /* empty: there is no surface */
	gboolean shown;                 /* the video on the screen is this one's */
	gint over;                      /* it lies on the video: VLC's subtitles */
	struct _SurfaceViewWidget *widget;   /* for the main thread; NULL once the view is gone */
};

struct surface_place *surface_place_ref(struct surface_place *place);
void surface_place_unref(struct surface_place *place);
struct gx_picture;
/* Shows a picture of a video there, or what one of the host's decoders gave
 * last; FALSE if the surface is gone. */
gboolean surface_place_show(struct surface_place *place, const struct gx_picture *picture);
gboolean surface_place_show_decoded(struct surface_place *place, long decoder, int on_time);
/* The same for one that lies on the video: the texture (taken over) becomes part of the window, which is above the video. */
gboolean surface_place_show_over(struct surface_place *place, GdkTexture *texture);

struct _SurfaceViewWidget {
	GtkWidget parent_instance;
	struct surface_place *place;
	GdkTexture *texture;
	gboolean needs_flip;
	void (*frame_callback)(SurfaceViewWidget *surface_view_widget);
	gpointer frame_callback_data;
};

struct _SurfaceViewWidgetClass {
	GtkWidgetClass parent_class;
};

void surface_view_widget_set_texture(SurfaceViewWidget *surface_view_widget, GdkTexture *texture, gboolean needs_flip);
