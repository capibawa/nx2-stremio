#include <gtk/gtk.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_view_Choreographer.h"

static jclass choreographer;
static jmethodID on_frame;
static gboolean frame_wanted;

/* The callbacks run in GTK's frame, so what they move is laid out and drawn in the same one. */
static void on_update(GdkFrameClock *clock, gpointer user_data)
{
	if (!frame_wanted)
		return;
	frame_wanted = FALSE;
	JNIEnv *env = get_jni_env();
	(*env)->CallStaticVoidMethod(env, choreographer, on_frame, (jlong)gdk_frame_clock_get_frame_time(clock) * 1000);
	report_exception(env);
}

JNIEXPORT jboolean JNICALL Java_android_view_Choreographer_native_1requestFrame(JNIEnv *env, jclass this)
{
	if (!choreographer) {
		choreographer = (*env)->NewGlobalRef(env, this);
		on_frame = (*env)->GetStaticMethodID(env, this, "onFrame", "(J)V");
	}
	frame_wanted = FALSE;
	/* All windows: the one that is drawing now may be closed before its next frame. */
	GListModel *windows = gtk_window_get_toplevels();
	for (guint i = 0; i < g_list_model_get_n_items(windows); i++) {
		GtkWidget *window = g_list_model_get_item(windows, i);
		if (gtk_widget_get_mapped(window)) {
			GdkFrameClock *clock = gtk_widget_get_frame_clock(window);
			if (!g_object_get_data(G_OBJECT(clock), "atl-choreographer")) {
				g_object_set_data(G_OBJECT(clock), "atl-choreographer", GINT_TO_POINTER(TRUE));
				g_signal_connect(clock, "update", G_CALLBACK(on_update), NULL);
			}
			gdk_frame_clock_request_phase(clock, GDK_FRAME_CLOCK_PHASE_UPDATE);
			frame_wanted = TRUE;
		}
		g_object_unref(window);
	}
	return frame_wanted;
}
