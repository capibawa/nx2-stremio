#include <gtk/gtk.h>
#include <jni.h>

#include "../defines.h"
#include "../util.h"
#include "../generated_headers/android_app_Dialog.h"

/* main app window */
extern GtkWindow *window;

static gboolean on_close_request(GtkWidget *dialog, jobject jobj)
{
	printf("on_close_request\n");
	JNIEnv *env = get_jni_env();
	J__DialogInterface__dismiss(env, jobj);
	return FALSE;
}

/* The window is as large as the screen: what is around the dialog is the dimmed part. */
static void on_press(GtkGestureClick *gesture, int n_press, double x, double y, jobject jobj)
{
	GtkWidget *dialog = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
	graphene_rect_t bounds;
	if (!gtk_widget_compute_bounds(gtk_window_get_child(GTK_WINDOW(dialog)), dialog, &bounds)
	    || graphene_rect_contains_point(&bounds, &GRAPHENE_POINT_INIT(x, y)))
		return;
	JNIEnv *env = get_jni_env();
	J__Dialog__onTouchOutside(env, jobj);
	report_exception(env);
}

/* Back for the dialog that toplevel is the window of; false if it is not one's. */
gboolean dialog_back_pressed(GtkRoot *toplevel)
{
	jobject dialog = toplevel ? g_object_get_data(G_OBJECT(toplevel), "dialog-jobject") : NULL;
	if (!dialog)
		return FALSE;

	JNIEnv *env = get_jni_env();
	J__Dialog__onBackPressed(env, dialog);
	report_exception(env);
	return TRUE;
}

/* The window stays after this, closed, for those who still ask it something. */
static void on_destroy(GtkWidget *dialog, gpointer user_data)
{
	jobject jobj = g_object_steal_data(G_OBJECT(dialog), "dialog-jobject");
	if (!jobj)
		return;
	JNIEnv *env = get_jni_env();
	_UNREF(jobj);
}

JNIEXPORT jlong JNICALL Java_android_app_Dialog_nativeInit(JNIEnv *env, jobject this, jlong decor_view_ptr)
{
	GtkWidget *decor_view = GTK_WIDGET(_PTR(decor_view_ptr));
	GtkWidget *dialog = gtk_window_new();
	gtk_window_set_transient_for(GTK_WINDOW(dialog), window);
	if (getenv("ATL_DISABLE_WINDOW_DECORATIONS"))
		gtk_window_set_decorated(GTK_WINDOW(dialog), FALSE);
	gtk_window_set_child(GTK_WINDOW(dialog), gtk_widget_get_parent(decor_view));
	jobject this_ref = _REF(this);
	g_signal_connect(GTK_WINDOW(dialog), "close-request", G_CALLBACK(on_close_request), this_ref);
	g_object_set_data(G_OBJECT(dialog), "dialog-jobject", this_ref);
	g_signal_connect(dialog, "destroy", G_CALLBACK(on_destroy), NULL);
	GtkGesture *press = gtk_gesture_click_new();
	g_signal_connect(press, "pressed", G_CALLBACK(on_press), this_ref);
	gtk_widget_add_controller(dialog, GTK_EVENT_CONTROLLER(press));
	return _INTPTR(g_object_ref(dialog));
}

JNIEXPORT void JNICALL Java_android_app_Dialog_nativeSetTitle(JNIEnv *env, jobject this, jlong ptr, jstring title)
{
	GtkWindow *dialog = GTK_WINDOW(_PTR(ptr));
	const char *nativeTitle = (*env)->GetStringUTFChars(env, title, NULL);
	gtk_window_set_title(dialog, nativeTitle);
	(*env)->ReleaseStringUTFChars(env, title, nativeTitle);
}

JNIEXPORT void JNICALL Java_android_app_Dialog_nativeSetContentView(JNIEnv *env, jobject this, jlong ptr, jlong widget_ptr)
{
	GtkWindow *dialog = GTK_WINDOW(_PTR(ptr));
	GtkWidget *widget = GTK_WIDGET(_PTR(widget_ptr));

	gtk_window_set_child(dialog, gtk_widget_get_parent(widget));
}

static GtkAlign align(jint gravity, int shift)
{
	switch (gravity >> shift & 7) {
		case 3:
			return GTK_ALIGN_START;
		case 5:
			return GTK_ALIGN_END;
		case 7:
			return GTK_ALIGN_FILL;
		default:
			return GTK_ALIGN_CENTER;
	}
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
/* x, y: from the left and the top, for a dialog that is there */
JNIEXPORT void JNICALL Java_android_app_Dialog_nativeShow(JNIEnv *env, jobject this, jlong ptr, jint gravity, jint x, jint y, jfloat dim)
{
	GtkWindow *dialog = GTK_WINDOW(_PTR(ptr));
	GtkWidget *decor_view = gtk_window_get_child(dialog);
	gtk_widget_set_halign(decor_view, align(gravity, 0));
	gtk_widget_set_valign(decor_view, align(gravity, 4));
	gtk_widget_set_margin_start(decor_view, x);
	gtk_widget_set_margin_top(decor_view, y);

	char *css = g_strdup_printf("window { background: #000000%02x; }", (int)(dim * 255));
	GtkCssProvider *provider = gtk_css_provider_new();
	gtk_css_provider_load_from_string(provider, css);
	g_free(css);
	GtkStyleContext *style_context = gtk_widget_get_style_context(GTK_WIDGET(dialog));
	GtkStyleProvider *old_provider = g_object_get_data(G_OBJECT(dialog), "dim");
	if (old_provider)
		gtk_style_context_remove_provider(style_context, old_provider);
	gtk_style_context_add_provider(style_context, GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_USER);
	g_object_set_data_full(G_OBJECT(dialog), "dim", provider, g_object_unref);

	gtk_window_present(dialog);
}
#pragma GCC diagnostic pop

JNIEXPORT void JNICALL Java_android_app_Dialog_nativeClose(JNIEnv *env, jobject this, jlong ptr)
{
	GtkWindow *dialog = GTK_WINDOW(_PTR(ptr));
	gtk_window_close(dialog);
}

JNIEXPORT jboolean JNICALL Java_android_app_Dialog_nativeIsShowing(JNIEnv *env, jobject this, jlong ptr)
{
	GtkWindow *dialog = GTK_WINDOW(_PTR(ptr));
	return gtk_widget_is_visible(GTK_WIDGET(dialog));
}
