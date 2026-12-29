#ifndef WRAPPER_WIDGET_H
#define WRAPPER_WIDGET_H

#include <gtk/gtk.h>
#include <jni.h>

G_DECLARE_FINAL_TYPE(WrapperWidget, wrapper_widget, WRAPPER, WIDGET, GtkWidget)

struct _WrapperWidget {
	GtkWidget parent_instance;
	GtkWidget *child;
	GtkEventController *key_controller; /* on the window, if this gets its keys */
	GtkEventController *touch_controller; /* and its touches */
	GdkPaintable *background;
	GdkPaintable *foreground;
	JavaVM *jvm;
	jobject jobj;
	jobject canvas;
	int layout_width;
	int layout_height;
	int real_width;
	int real_height;
	gboolean needs_allocation;
	gboolean intercepting_touch;
	gboolean custom_dispatch_touch;
	gboolean hover_exit_pending;
	int hover_x;
	int hover_y;
	bool have_custom_draw_method;
	bool have_custom_computeScroll;
	bool lets_children_out;  /* children may draw outside of their bounds */
	bool custom_child_order; /* ask Java in which order to draw children */
	bool placed;
	bool transformed;
	int x, y; /* where the parent's layout put it, without the translation */
	float translation_x, translation_y, scale_x, scale_y, rotation;
	float pivot_x, pivot_y; /* NAN: the middle */
	GtkRoot *root; /* the window it was put in last: GTK has already forgotten it when Java is told that the view leaves */
	bool outline_clips;
	GskRoundedRect outline;
	bool outline_own; /* of the view's background */
	float outline_alpha;
	float z; /* the height above the parent; 0: no shadow */
	float density;
};

struct _WrapperWidgetClass {
	GtkWidgetClass parent_class;
};

extern GtkWidget *currently_unmapping;
extern gint64 frame_time; /* of the last frame, until the messages after it have begun */

GtkWidget *wrapper_widget_new(void);
void wrapper_widget_set_window_root(WrapperWidget *wrapper);
void wrapper_widget_set_child(WrapperWidget *parent, GtkWidget *child);
void wrapper_widget_set_jobject(WrapperWidget *wrapper, JNIEnv *env, jobject jobj);
/* The methods that a view's class has in place of View's (View.ownMethods). */
enum {
	OWN_DRAW = 1,
	OWN_CLICK = 2,
	OWN_TOUCH = 4,
	OWN_DISPATCH_TOUCH = 8,
	OWN_INTERCEPT_TOUCH = 16,
	OWN_COMPUTE_SCROLL = 32,
	OWN_GENERIC_MOTION = 64,
	OWN_HOVER = 128,
};
int own_methods(JNIEnv *env, jobject view);
void wrapper_widget_queue_draw(WrapperWidget *wrapper);
void wrapper_widget_set_layout_params(WrapperWidget *wrapper, int width, int height);
void wrapper_widget_set_background(WrapperWidget *wrapper, GdkPaintable *paintable);
void wrapper_widget_set_foreground(WrapperWidget *wrapper, GdkPaintable *paintable);
void wrapper_widget_draw(WrapperWidget *wrapper, GdkPaintable *paintable, GtkSnapshot *snapshot);
void wrapper_widget_place(WrapperWidget *wrapper);
void wrapper_widget_consume_touch_events(WrapperWidget *wrapper);

void _setOnTouchListener(JNIEnv *env, jobject this, GtkWidget *widget);
GtkEventController *window_touch_controller_new(WrapperWidget *root_view);

#endif
