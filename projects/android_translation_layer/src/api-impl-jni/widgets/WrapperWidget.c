#include <gtk/gtk.h>
#include <math.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_view_View.h"

#include "../app/android_app_Activity.h"
#include "WrapperWidget.h"
#include "src/api-impl-jni/views/AndroidLayout.h"

G_DEFINE_TYPE(WrapperWidget, wrapper_widget, GTK_TYPE_WIDGET)

typedef enum { ATL_ID = 1,
	       ATL_ID_NAME,
	       ATL_CLASS_NAME,
	       ATL_SUPER_CLASS_NAMES,
	       N_PROPERTIES } WrapperWidgetProperty;
static GParamSpec *wrapper_widget_properties[N_PROPERTIES] = {
	NULL,
};

static void wrapper_widget_set_property(GObject *object, guint property_id, const GValue *value, GParamSpec *pspec)
{
	switch ((WrapperWidgetProperty)property_id) {
		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
			break;
	}
}

static void wrapper_widget_get_property(GObject *object, guint property_id, GValue *value, GParamSpec *pspec)
{
	WrapperWidget *self = WRAPPER_WIDGET(object);

	JNIEnv *env = get_jni_env();

	jobject jobj = self->jobj;
	jclass class = _CLASS(jobj);

	switch ((WrapperWidgetProperty)property_id) {
		case ATL_ID: {
			jint id_jint = J__View__getId(env, jobj);
			if ((*env)->ExceptionCheck(env))
				(*env)->ExceptionDescribe(env);

			const char *id = g_markup_printf_escaped("0x%08x", id_jint);
			g_value_set_string(value, id);
			break;
		}

		case ATL_ID_NAME: {
			jstring id_name_jstring = J__View__getIdName(env, jobj);
			if ((*env)->ExceptionCheck(env))
				(*env)->ExceptionDescribe(env);

			const char *id_name = (*env)->GetStringUTFChars(env, id_name_jstring, NULL);
			g_value_set_string(value, id_name);

			(*env)->ReleaseStringUTFChars(env, id_name_jstring, id_name);
			break;
		}

		case ATL_CLASS_NAME: {
			jstring class_name_jstring = J__Class__getName(env, class);
			if ((*env)->ExceptionCheck(env))
				(*env)->ExceptionDescribe(env);

			const char *class_name = (*env)->GetStringUTFChars(env, class_name_jstring, NULL);
			g_value_set_string(value, class_name);

			(*env)->ReleaseStringUTFChars(env, class_name_jstring, class_name);
			break;
		}

		case ATL_SUPER_CLASS_NAMES: {
			jstring super_classes_names_obj = J__View__getAllSuperClasses(env, jobj);
			if ((*env)->ExceptionCheck(env))
				(*env)->ExceptionDescribe(env);

			const char *super_classes_names = (*env)->GetStringUTFChars(env, super_classes_names_obj, NULL);
			g_value_set_string(value, super_classes_names);

			(*env)->ReleaseStringUTFChars(env, super_classes_names_obj, super_classes_names);
			break;
		}

		default:
			G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, pspec);
			break;
	}
}

static void wrapper_widget_init(WrapperWidget *wrapper_widget)
{
	wrapper_widget->scale_x = wrapper_widget->scale_y = 1;
}

static void wrapper_widget_dispose(GObject *wrapper_widget)
{
	GtkWidget *widget = GTK_WIDGET(wrapper_widget);
	GtkWidget *child = gtk_widget_get_first_child(widget);
	while (child) {
		GtkWidget *_child = gtk_widget_get_next_sibling(child);
		gtk_widget_unparent(child);
		child = _child;
	}
	WrapperWidget *wrapper = WRAPPER_WIDGET(wrapper_widget);
	g_clear_object(&wrapper->background);
	g_clear_object(&wrapper->foreground);
	if (wrapper->jvm) {
		JNIEnv *env;
		(*wrapper->jvm)->GetEnv(wrapper->jvm, (void **)&env, JNI_VERSION_1_6);
		if (wrapper->jobj)
			_WEAK_UNREF(wrapper->jobj);
		if (wrapper->canvas)
			_UNREF(wrapper->canvas);
	}
	G_OBJECT_CLASS(wrapper_widget_parent_class)->dispose(wrapper_widget);
}

GtkSizeRequestMode wrapper_widget_get_request_mode(GtkWidget *widget)
{
	WrapperWidget *wrapper = WRAPPER_WIDGET(widget);
	return gtk_widget_get_request_mode(wrapper->child);
}

void wrapper_widget_measure(GtkWidget *widget, GtkOrientation orientation, int for_size, int *minimum, int *natural, int *minimum_baseline, int *natural_baseline)
{
	WrapperWidget *wrapper = WRAPPER_WIDGET(widget);
	gtk_widget_measure(wrapper->child, orientation, for_size, minimum, natural, minimum_baseline, natural_baseline);
	if (orientation == GTK_ORIENTATION_HORIZONTAL && (wrapper->layout_width > 0)) {
		*minimum = *natural = wrapper->layout_width;
	} else if (orientation == GTK_ORIENTATION_VERTICAL && (wrapper->layout_height > 0)) {
		*minimum = *natural = wrapper->layout_height;
	}
}

void wrapper_widget_allocate(GtkWidget *widget, int width, int height, int baseline)
{
	WrapperWidget *wrapper = WRAPPER_WIDGET(widget);
	if (!width && !height) {
		width = wrapper->real_width;
		height = wrapper->real_height;
	}
	GtkAllocation allocation = {
		.x = 0,
		.y = 0,
		.width = width,
		.height = height,
	};

	if (wrapper->have_custom_computeScroll) {
		// The child needs to know its size before calling computeScroll, so we allocate it twice.
		// second allocate will not trigger onLayout, because of unchanged size
		gtk_widget_size_allocate(wrapper->child, &allocation, baseline);

		JNIEnv *env;
		(*wrapper->jvm)->GetEnv(wrapper->jvm, (void **)&env, JNI_VERSION_1_6);
		J__View__computeScroll(env, wrapper->jobj);
		report_exception(env);
		allocation.x = -J__View__getScrollX(env, wrapper->jobj);
		allocation.y = -J__View__getScrollY(env, wrapper->jobj);
	}

	if (ATL_IS_ANDROID_LAYOUT(gtk_widget_get_layout_manager(wrapper->child))) {
		AndroidLayout *layout = ATL_ANDROID_LAYOUT(gtk_widget_get_layout_manager(wrapper->child));
		if (layout->real_width != width || layout->real_height != height) {
			layout->real_width = width;
			layout->real_height = height;
			if (!layout->needs_allocation)
				atl_safe_gtk_widget_queue_allocate(wrapper->child);
		}
		if (layout->needs_allocation)
			gtk_widget_size_allocate(wrapper->child, &allocation, baseline);
		else
			gtk_widget_size_allocate(wrapper->child, &(GtkAllocation){.x = allocation.x, .y = allocation.y}, baseline);
	} else {
		gtk_widget_size_allocate(wrapper->child, &allocation, baseline);
	}
}

/* The shadow that a raised view throws on what is behind it, as Android's renderer draws it:
 * a wide one away from the light (a disc in front of the screen) and a narrow one all around.
 * The places and strengths are those that Android has for televisions. */
static void draw_shadow(WrapperWidget *wrapper, WrapperWidget *parent, GdkSnapshot *snapshot)
{
	const graphene_rect_t *bounds = &wrapper->outline.bounds;
	graphene_point_t place;
	if (!wrapper->scale_x || !wrapper->scale_y)
		return;
	if (parent && !parent->lets_children_out) {
		/* nothing of it is seen if the view fills the parent, which clips it */
		graphene_rect_t in_parent;
		if (gtk_widget_compute_bounds(GTK_WIDGET(wrapper), GTK_WIDGET(parent), &in_parent)
		    && in_parent.origin.x <= 0 && in_parent.origin.x + in_parent.size.width >= parent->real_width
		    && in_parent.origin.y <= 0 && in_parent.origin.y + in_parent.size.height >= parent->real_height)
			return;
	}
	GtkWidget *root = GTK_WIDGET(gtk_widget_get_root(GTK_WIDGET(wrapper)));
	graphene_rect_get_center(bounds, &place);
	if (!root || !gtk_widget_compute_point(GTK_WIDGET(wrapper), root, &place, &place))
		return;

	float z = wrapper->z;
	float light_x = gtk_widget_get_width(root) / 2.f, light_y = -400 * wrapper->density;
	float light_z = 600 * wrapper->density, light_radius = 800 * wrapper->density;
	float stretch = z / (light_z - z);
	float blur = light_radius * stretch;
	float half = (bounds->size.width + bounds->size.height) / 4;
	/* GTK leaves out what is inside of the outline, but the view may have rounder corners than an outline that the app made */
	float inside = wrapper->outline_own ? 0 : MIN(16 * wrapper->density, MIN(bounds->size.width, bounds->size.height) / 2);
	GskRoundedRect hidden = wrapper->outline;
	gsk_rounded_rect_shrink(&hidden, inside, inside, inside, inside);
	/* the numbers with blur and edge fit GTK's shadow to Android's fall-off, exp(-4 x²) between both ends of the blur */
	gtk_snapshot_append_outset_shadow(snapshot, &hidden, &(GdkRGBA){.alpha = 0.3f * wrapper->outline_alpha},
	                                  (place.x - light_x) * stretch / wrapper->scale_x, (place.y - light_y) * stretch / wrapper->scale_y,
	                                  inside + half * stretch - blur / 6, blur);
	float edge = z / 2;
	gtk_snapshot_append_outset_shadow(snapshot, &hidden, &(GdkRGBA){.alpha = 0.15f / (1 + z / 128) * wrapper->outline_alpha},
	                                  0, 0, inside + 0.42f * edge, 0.48f * edge);
}

/* this is used to avoid queing layout changes in the middle of snapshotting */
int snapshot_in_progress = 0;
static gint64 views_time; /* spent in snapshots of the windows' roots, for this picture */
static void wrapper_widget_snapshot(GtkWidget *widget, GdkSnapshot *snapshot)
{
	JNIEnv *env = get_jni_env();
	(*env)->PushLocalFrame(env, 16); /* GTK is not called from Java: nothing else would end the references made here */
	snapshot_in_progress++;

	WrapperWidget *wrapper = WRAPPER_WIDGET(widget);
	gint64 start = wrapper->key_controller ? g_get_monotonic_time() : 0;
	GtkWidget *parent = gtk_widget_get_parent(widget);
	if (parent)
		parent = gtk_widget_get_parent(parent);
	gboolean clips = wrapper->real_height > 0 && wrapper->real_width > 0
	              && !(parent && WRAPPER_IS_WIDGET(parent) && WRAPPER_WIDGET(parent)->lets_children_out);
	if (wrapper->z > 0)
		draw_shadow(wrapper, parent && WRAPPER_IS_WIDGET(parent) ? WRAPPER_WIDGET(parent) : NULL, snapshot);
	if (clips)
		gtk_snapshot_push_clip(snapshot, &GRAPHENE_RECT_INIT(0, 0, wrapper->real_width, wrapper->real_height));
	if (wrapper->outline_clips)
		gtk_snapshot_push_rounded_clip(snapshot, &wrapper->outline);
	if (wrapper->have_custom_draw_method) {
		_SET_LONG_FIELD(wrapper->canvas, "snapshot", _INTPTR(snapshot));
		J__View__draw(env, wrapper->jobj, wrapper->canvas);
		report_exception(env);
	} else {
		GtkWidget *widget = &wrapper->parent_instance;
		wrapper_widget_draw(wrapper, wrapper->background, snapshot);
		GtkWidget *child = gtk_widget_get_first_child(widget);
		while (child) {
			gtk_widget_snapshot_child(widget, child, snapshot);
			child = gtk_widget_get_next_sibling(child);
		}
		wrapper_widget_draw(wrapper, wrapper->foreground, snapshot);
	}
	if (wrapper->outline_clips)
		gtk_snapshot_pop(snapshot);
	if (clips)
		gtk_snapshot_pop(snapshot);

	if (start)
		views_time += g_get_monotonic_time() - start;
	snapshot_in_progress--;
	(*env)->PopLocalFrame(env, NULL);
}

static void wrapper_widget_class_init(WrapperWidgetClass *class)
{
	GObjectClass *object_class = G_OBJECT_CLASS(class);
	GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(class);

	object_class->dispose = wrapper_widget_dispose;

	widget_class->get_request_mode = wrapper_widget_get_request_mode;
	widget_class->measure = wrapper_widget_measure;
	widget_class->size_allocate = wrapper_widget_allocate;
	widget_class->snapshot = wrapper_widget_snapshot;

	object_class->set_property = wrapper_widget_set_property;
	object_class->get_property = wrapper_widget_get_property;

	// According to testing, these properties are not evaluated till we open the GtkInspector
	wrapper_widget_properties[ATL_ID] = g_param_spec_string("ATL-id", "ATL: ID", "ID of the component", "", G_PARAM_READABLE);
	wrapper_widget_properties[ATL_ID_NAME] = g_param_spec_string("ATL-id-name", "ATL: ID name", "Name of the ID of the component", "", G_PARAM_READABLE);
	wrapper_widget_properties[ATL_CLASS_NAME] = g_param_spec_string("ATL-class-name", "ATL: Class name", "Name of the class of the component", "", G_PARAM_READABLE);
	wrapper_widget_properties[ATL_SUPER_CLASS_NAMES] = g_param_spec_string("ATL-superclasses-names", "ATL: Super classes names", "Names of all the superclasses of the component class", "", G_PARAM_READABLE);

	g_object_class_install_properties(object_class, N_PROPERTIES, wrapper_widget_properties);
}

/* Moving, scaling or turning a view neither changes its layout nor what it draws. */
void wrapper_widget_place(WrapperWidget *wrapper)
{
	/* GTK fails on a hidden widget that waits for its layout; it is placed when it is shown */
	if (!gtk_widget_get_visible(GTK_WIDGET(wrapper)))
		return;
	GskTransform *transform = gsk_transform_translate(NULL, &GRAPHENE_POINT_INIT(wrapper->x + wrapper->translation_x, wrapper->y + wrapper->translation_y));
	if (wrapper->transformed) {
		float pivot_x = isnan(wrapper->pivot_x) ? wrapper->real_width / 2.f : wrapper->pivot_x;
		float pivot_y = isnan(wrapper->pivot_y) ? wrapper->real_height / 2.f : wrapper->pivot_y;
		transform = gsk_transform_translate(transform, &GRAPHENE_POINT_INIT(pivot_x, pivot_y));
		transform = gsk_transform_rotate(transform, wrapper->rotation);
		transform = gsk_transform_scale(transform, wrapper->scale_x, wrapper->scale_y);
		transform = gsk_transform_translate(transform, &GRAPHENE_POINT_INIT(-pivot_x, -pivot_y));
	}
	int width = wrapper->needs_allocation ? wrapper->real_width : 0;
	int height = wrapper->needs_allocation ? wrapper->real_height : 0;
	/* Java has measured the view, which GTK does not know: asking it for this makes it take note
	 * of a waiting request, without which it fails or leaves the content as it was */
	gtk_widget_get_request_mode(GTK_WIDGET(wrapper));
	gtk_widget_allocate(GTK_WIDGET(wrapper), width, height, -1, transform);
}

GtkWidget *wrapper_widget_new(void)
{
	return g_object_new(wrapper_widget_get_type(), NULL);
}

void wrapper_widget_set_child(WrapperWidget *parent, GtkWidget *child) // TODO: make sure there can only be one child
{
	gtk_widget_insert_before(child, GTK_WIDGET(parent), NULL);
	parent->child = child;
}

static guint queue_queue_redraw(GtkWidget *widget)
{
	gtk_widget_queue_draw(widget);
	g_object_unref(widget);
	return G_SOURCE_REMOVE;
}

void wrapper_widget_queue_draw(WrapperWidget *wrapper)
{
	if (wrapper->have_custom_draw_method) {
		if (atl_can_invalidate())
			gtk_widget_queue_draw(GTK_WIDGET(wrapper));
		else
			/* GTK+ uses G_PRIORITY_HIGH_IDLE + 10 for resizing operations, and G_PRIORITY_HIGH_IDLE + 20 for redrawing operations. */
			g_idle_add_full(G_PRIORITY_HIGH_IDLE + 20, G_SOURCE_FUNC(queue_queue_redraw), g_object_ref(wrapper), NULL);
	}

	if (wrapper->child)
		gtk_widget_queue_draw(wrapper->child);
	if (wrapper->have_custom_computeScroll) {
		atl_safe_gtk_widget_queue_allocate(GTK_WIDGET(wrapper));
	}
}

static bool on_click(GtkGestureClick *gesture, int n_press, double x, double y, jobject this)
{
	JNIEnv *env = get_jni_env();

	bool ret = J__View__performClick(env, this);
	report_exception(env);

	return ret;
}

#define KEYCODE_0             7 /* KEYCODE_[1-9] = [8-16] */
#define KEYCODE_DPAD_UP       19
#define KEYCODE_DPAD_DOWN     20
#define KEYCODE_DPAD_LEFT     21
#define KEYCODE_DPAD_RIGHT    22
#define KEYCODE_A             29 /* KEYCODE_[B-Z] = [30-54] */
#define KEYCODE_COMMA         55
#define KEYCODE_PERIOD        56
#define KEYCODE_TAB           61
#define KEYCODE_SPACE         62
#define KEYCODE_ENTER         66
#define KEYCODE_DEL           67
#define KEYCODE_GRAVE         68
#define KEYCODE_MINUS         69
#define KEYCODE_EQUALS        70
#define KEYCODE_LEFT_BRACKET  71
#define KEYCODE_RIGHT_BRACKET 72
#define KEYCODE_BACKSLASH     73
#define KEYCODE_SEMICOLON     74
#define KEYCODE_APOSTROPHE    75
#define KEYCODE_SLASH         76
#define KEYCODE_AT            77
#define KEYCODE_PLUS          81
#define KEYCODE_PAGE_UP       92
#define KEYCODE_PAGE_DOWN     93
#define KEYCODE_ESCAPE        111
#define KEYCODE_FORWARD_DEL   112
#define KEYCODE_MOVE_HOME     122
#define KEYCODE_MOVE_END      123
#define KEYCODE_INSERT        124
#define KEYCODE_MEDIA_PLAY_PAUSE   85
#define KEYCODE_MEDIA_REWIND       89
#define KEYCODE_MEDIA_FAST_FORWARD 90
#define KEYCODE_F1            131 /* KEYCODE_F[2-12] = [132-142] */
#define KEYCODE_NUMPAD_0      144 /* KEYCODE_NUMPAD_[1-9] = [145-153] */

static int map_key_code(int key_code)
{
	if (key_code >= GDK_KEY_0 && key_code <= GDK_KEY_9)
		return key_code - GDK_KEY_0 + KEYCODE_0;
	if (key_code >= GDK_KEY_a && key_code <= GDK_KEY_z)
		return key_code - GDK_KEY_a + KEYCODE_A;
	else if (key_code >= GDK_KEY_A && key_code <= GDK_KEY_Z)
		return key_code - GDK_KEY_A + KEYCODE_A;
	else if (key_code >= GDK_KEY_F1 && key_code <= GDK_KEY_F12)
		return key_code - GDK_KEY_F1 + KEYCODE_F1;
	else if (key_code >= GDK_KEY_KP_0 && key_code <= GDK_KEY_KP_9)
		return key_code - GDK_KEY_KP_0 + KEYCODE_NUMPAD_0;
	switch (key_code) {
		case GDK_KEY_Up:
			return KEYCODE_DPAD_UP;
		case GDK_KEY_Down:
			return KEYCODE_DPAD_DOWN;
		case GDK_KEY_Left:
			return KEYCODE_DPAD_LEFT;
		case GDK_KEY_Right:
			return KEYCODE_DPAD_RIGHT;
		case GDK_KEY_comma:
			return KEYCODE_COMMA;
		case GDK_KEY_period:
			return KEYCODE_PERIOD;
		case GDK_KEY_Tab:
			return KEYCODE_TAB;
		case GDK_KEY_space:
			return KEYCODE_SPACE;
		case GDK_KEY_Return:
			return KEYCODE_ENTER;
		case GDK_KEY_BackSpace:
			return KEYCODE_DEL;
		case GDK_KEY_grave:
			return KEYCODE_GRAVE;
		case GDK_KEY_minus:
			return KEYCODE_MINUS;
		case GDK_KEY_equal:
			return KEYCODE_EQUALS;
		case GDK_KEY_bracketleft:
			return KEYCODE_LEFT_BRACKET;
		case GDK_KEY_bracketright:
			return KEYCODE_RIGHT_BRACKET;
		case GDK_KEY_backslash:
			return KEYCODE_BACKSLASH;
		case GDK_KEY_semicolon:
			return KEYCODE_SEMICOLON;
		case GDK_KEY_apostrophe:
			return KEYCODE_APOSTROPHE;
		case GDK_KEY_slash:
			return KEYCODE_SLASH;
		case GDK_KEY_at:
			return KEYCODE_AT;
		case GDK_KEY_plus:
			return KEYCODE_PLUS;
		case GDK_KEY_Page_Up:
			return KEYCODE_PAGE_UP;
		case GDK_KEY_Page_Down:
			return KEYCODE_PAGE_DOWN;
		case GDK_KEY_Escape:
			return KEYCODE_ESCAPE;
		case GDK_KEY_Delete:
			return KEYCODE_FORWARD_DEL;
		case GDK_KEY_Home:
			return KEYCODE_MOVE_HOME;
		case GDK_KEY_End:
			return KEYCODE_MOVE_END;
		case GDK_KEY_Insert:
			return KEYCODE_INSERT;
		case GDK_KEY_AudioPlay:
			return KEYCODE_MEDIA_PLAY_PAUSE;
		case GDK_KEY_AudioRewind:
			return KEYCODE_MEDIA_REWIND;
		case GDK_KEY_AudioForward:
			return KEYCODE_MEDIA_FAST_FORWARD;
		default:
			return key_code;
	}
}

#define META_SHIFT_ON     (1 << 0)
#define META_ALT_ON       (1 << 1)
#define META_CTRL_ON      (1 << 12)
#define META_META_ON      (1 << 16)
#define META_CAPS_LOCK_ON (1 << 20)

static int map_meta_state(GdkModifierType state)
{
	int meta_state = 0;
	if (state & GDK_SHIFT_MASK)
		meta_state |= META_SHIFT_ON;
	if (state & GDK_CONTROL_MASK)
		meta_state |= META_CTRL_ON;
	if (state & GDK_META_MASK)
		meta_state |= META_META_ON;
	if (state & GDK_ALT_MASK)
		meta_state |= META_ALT_ON;
	if (state & GDK_LOCK_MASK)
		meta_state |= META_CAPS_LOCK_ON;
	return meta_state;
}

#define ACTION_DOWN 0
#define ACTION_UP   1

gboolean dialog_back_pressed(GtkRoot *toplevel);

/* the parts of GTK's frame, and within its painting what it takes to ask the views what to draw */
struct spent {
	gint64 update, layout, views, pixels;
};

/* How long drawing takes, every five seconds in which there was some. */
static struct {
	gint64 since, last;
	int frames;
	gint64 longest;
	int over; /* frames that took longer than the screen gives them */
	struct spent frame, all, slow; /* this one, all, those over */
	/* What is felt: the time from one picture to the next while things move, and from a button to the picture after it. */
	gint64 shown, moving_time, longest_gap;
	int moving, late;
	gint64 pressed, press_time, longest_press;
	int presses;
	guint key;
} timing;

gint64 frame_time;

#define STILL (300 * 1000) /* so long without a picture, nothing was moving */
#define LATE (25 * 1000)   /* a picture of the screen's sixty a second was left out */
#define SLOW (150 * 1000)  /* a button that long without a picture is said */

static void timing_pressed(guint key)
{
	if (!timing.pressed) {
		timing.pressed = g_get_monotonic_time();
		timing.key = key;
	}
}

/* OK and Back do what they do when they are let go: from then on, if nothing was drawn until then */
static void timing_released(void)
{
	if (timing.pressed)
		timing.pressed = g_get_monotonic_time();
}

static void timing_shown(void)
{
	gint64 gap = timing.last - timing.shown;
	timing.shown = timing.last;
	if (gap < STILL) {
		timing.moving++;
		timing.moving_time += gap;
		timing.longest_gap = MAX(timing.longest_gap, gap);
		if (gap > LATE)
			timing.late++;
	}
	if (timing.pressed) {
		gint64 time = timing.last - timing.pressed;
		timing.pressed = 0;
		timing.presses++;
		timing.press_time += time;
		timing.longest_press = MAX(timing.longest_press, time);
		if (time > SLOW)
			g_print("button %s: %d ms to the next picture\n", gdk_keyval_name(timing.key), (int)(time / 1000));
	}
}

static gint64 timing_lap(void)
{
	gint64 now = g_get_monotonic_time();
	gint64 lap = now - timing.last;
	timing.last = now;
	return lap;
}

static gint64 spent_time(const struct spent *spent)
{
	return spent->update + spent->layout + spent->views + spent->pixels;
}

static void spent_add(struct spent *to, const struct spent *spent)
{
	to->update += spent->update;
	to->layout += spent->layout;
	to->views += spent->views;
	to->pixels += spent->pixels;
}

#define EACH "each: animations %d us, layout %d us, views %d us, pixels %d us"
#define OF_EACH(spent, frames) (int)((spent).update / (frames)), (int)((spent).layout / (frames)), (int)((spent).views / (frames)), (int)((spent).pixels / (frames))

static void on_frame_phase(GdkFrameClock *clock, gpointer phase)
{
	switch (GPOINTER_TO_INT(phase)) {
		case GDK_FRAME_CLOCK_PHASE_BEFORE_PAINT:
			timing_lap();
			timing.frame = (struct spent){ 0 };
			break;
		case GDK_FRAME_CLOCK_PHASE_UPDATE:
			timing.frame.update += timing_lap();
			break;
		case GDK_FRAME_CLOCK_PHASE_LAYOUT:
			timing.frame.layout += timing_lap();
			break;
		case GDK_FRAME_CLOCK_PHASE_PAINT:
			timing.frame.views = views_time;
			timing.frame.pixels = timing_lap() - views_time;
			views_time = 0;
			gint64 time = spent_time(&timing.frame);
			frame_time = time;
			timing.frames++;
			spent_add(&timing.all, &timing.frame);
			timing.longest = MAX(timing.longest, time);
			if (time > G_USEC_PER_SEC / 60) {
				timing.over++;
				spent_add(&timing.slow, &timing.frame);
			}
			timing_shown();
			if (timing.last - timing.since < 5 * G_USEC_PER_SEC)
				break;
			if (timing.since) {
				g_print("drawing: %d frames in %d ms; " EACH "; %d over 16 ms, longest %d ms\n",
				        timing.frames, (int)((timing.last - timing.since) / 1000), OF_EACH(timing.all, timing.frames), timing.over, (int)(timing.longest / 1000));
				if (timing.over)
					g_print("over 16 ms: %d frames; " EACH "\n", timing.over, OF_EACH(timing.slow, timing.over));
			}
			if (timing.moving)
				g_print("moving: %d pictures, %d ms apart, %d late, longest %d ms; button to picture: %d times, %d ms, longest %d ms\n",
				        timing.moving, (int)(timing.moving_time / timing.moving / 1000), timing.late, (int)(timing.longest_gap / 1000),
				        timing.presses, (int)(timing.presses ? timing.press_time / timing.presses / 1000 : 0), (int)(timing.longest_press / 1000));
			timing.since = timing.last;
			timing.all = timing.slow = (struct spent){ 0 };
			timing.longest = timing.frames = timing.over = 0;
			timing.moving_time = timing.longest_gap = timing.moving = timing.late = 0;
			timing.press_time = timing.longest_press = timing.presses = 0;
			break;
	}
}

/* Keys are handled at the window, whatever GTK's focus is: Android's views have their own. */
static gboolean dispatch_key(WrapperWidget *wrapper, int action, guint keyval, GdkModifierType state)
{
	static guint pressed_key;
	static gint64 down_time;
	static int repeat_count;

	if (action == ACTION_DOWN)
		timing_pressed(keyval);
	else
		timing_released();
	JNIEnv *env = get_jni_env();
	gint64 now = g_get_monotonic_time() / 1000;
	if (action == ACTION_DOWN && keyval == pressed_key) {
		repeat_count++;
	} else {
		repeat_count = 0;
		if (action == ACTION_DOWN)
			down_time = now;
	}
	pressed_key = action == ACTION_DOWN ? keyval : 0;
	jobject key_event = J_new__KeyEvent(env, down_time, now, action, map_key_code(keyval), repeat_count, map_meta_state(state));
	_SET_INT_FIELD(key_event, "unicodeValue", gdk_keyval_to_unicode(keyval));
	gboolean ret = J__View__dispatchWindowKeyEvent(env, wrapper->jobj, key_event);
	report_exception(env);
	(*env)->DeleteLocalRef(env, key_event);
	return ret;
}

static gboolean on_key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, WrapperWidget *wrapper)
{
	/* an activity behind the shown one, or a popup that isn't shown */
	if (!gtk_widget_get_mapped(GTK_WIDGET(wrapper)))
		return FALSE;
	if (dispatch_key(wrapper, ACTION_DOWN, keyval, state))
		return TRUE;
	/* Android's Back, unless a view took the key. */
	if (keyval != GDK_KEY_Escape)
		return FALSE;
	if (!dialog_back_pressed(gtk_widget_get_root(GTK_WIDGET(wrapper))))
		current_activity_back_pressed();
	return TRUE;
}

static gboolean on_key_released(GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, WrapperWidget *wrapper)
{
	return gtk_widget_get_mapped(GTK_WIDGET(wrapper)) && dispatch_key(wrapper, ACTION_UP, keyval, state);
}

static void time_frames(GtkWidget *widget)
{
	GdkFrameClock *clock = gtk_widget_get_frame_clock(widget);
	if (!clock || g_object_get_data(G_OBJECT(clock), "atl-timed"))
		return;
	g_object_set_data(G_OBJECT(clock), "atl-timed", GINT_TO_POINTER(TRUE));
	g_signal_connect_after(clock, "before-paint", G_CALLBACK(on_frame_phase), GINT_TO_POINTER(GDK_FRAME_CLOCK_PHASE_BEFORE_PAINT));
	g_signal_connect_after(clock, "update", G_CALLBACK(on_frame_phase), GINT_TO_POINTER(GDK_FRAME_CLOCK_PHASE_UPDATE));
	g_signal_connect_after(clock, "layout", G_CALLBACK(on_frame_phase), GINT_TO_POINTER(GDK_FRAME_CLOCK_PHASE_LAYOUT));
	g_signal_connect_after(clock, "paint", G_CALLBACK(on_frame_phase), GINT_TO_POINTER(GDK_FRAME_CLOCK_PHASE_PAINT));
}

static void on_window_root_mapped(GtkWidget *widget, gpointer user_data)
{
	JNIEnv *env = get_jni_env();
	time_frames(widget);
	J__View__onWindowRootMapped(env, WRAPPER_WIDGET(widget)->jobj);
	report_exception(env);
}

static void on_window_root_changed(GtkWidget *widget, GParamSpec *pspec, gpointer user_data)
{
	WrapperWidget *wrapper = WRAPPER_WIDGET(widget);
	GtkRoot *root = gtk_widget_get_root(widget);
	GtkEventController **controllers[] = {&wrapper->key_controller, &wrapper->touch_controller};
	for (int i = 0; i < G_N_ELEMENTS(controllers); i++) {
		if (!*controllers[i])
			continue;
		GtkWidget *old_root = gtk_event_controller_get_widget(*controllers[i]);
		if (old_root)
			gtk_widget_remove_controller(old_root, *controllers[i]);
		g_clear_object(controllers[i]);
	}
	if (root) {
		wrapper->key_controller = g_object_ref_sink(gtk_event_controller_key_new());
		g_signal_connect(wrapper->key_controller, "key-pressed", G_CALLBACK(on_key_pressed), wrapper);
		g_signal_connect(wrapper->key_controller, "key-released", G_CALLBACK(on_key_released), wrapper);
		gtk_widget_add_controller(GTK_WIDGET(root), g_object_ref(wrapper->key_controller));
		wrapper->touch_controller = g_object_ref_sink(window_touch_controller_new(wrapper));
		gtk_widget_add_controller(GTK_WIDGET(root), g_object_ref(wrapper->touch_controller));
	}
}

void wrapper_widget_set_window_root(WrapperWidget *wrapper)
{
	g_signal_connect(wrapper, "notify::root", G_CALLBACK(on_window_root_changed), NULL);
	g_signal_connect_after(wrapper, "map", G_CALLBACK(on_window_root_mapped), NULL);
	if (gtk_widget_get_root(GTK_WIDGET(wrapper)))
		on_window_root_changed(GTK_WIDGET(wrapper), NULL, NULL);
}

GtkWidget *currently_unmapping = NULL;

static void root_changed_cb(WrapperWidget *wrapper, GParamSpec *pspec, gpointer user_data)
{
	GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(wrapper));
	JNIEnv *env = get_jni_env();

	if (root) {
		wrapper->root = root;
		J__View__onAttachedToWindow(env, wrapper->jobj);
	} else {
		currently_unmapping = wrapper->child;
		J__View__onDetachedFromWindow(env, wrapper->jobj);
	}

	report_exception(env);
	if (!root)
		currently_unmapping = NULL;
}

void wrapper_widget_set_jobject(WrapperWidget *wrapper, JNIEnv *env, jobject jobj)
{
	JavaVM *jvm;
	(*env)->GetJavaVM(env, &jvm);
	wrapper->jvm = jvm;
	wrapper->jobj = _WEAK_REF(jobj);
	int own = own_methods(env, jobj);
	if (own & OWN_DRAW) {
		wrapper->have_custom_draw_method = true;
		wrapper->canvas = _REF(J_new__GskCanvas(env, 0));
	}

	if (own & OWN_CLICK) {
		GtkEventController *controller = GTK_EVENT_CONTROLLER(gtk_gesture_click_new());

		g_signal_connect(controller, "released", G_CALLBACK(on_click), wrapper->jobj);
		gtk_widget_add_controller(GTK_WIDGET(wrapper), controller);
		widget_set_needs_allocation(wrapper->child);
	}

	wrapper->custom_dispatch_touch = (own & OWN_DISPATCH_TOUCH) != 0;
	if (own & (OWN_TOUCH | OWN_DISPATCH_TOUCH)) {
		_setOnTouchListener(env, jobj, GTK_WIDGET(wrapper));
	}

	if (own & OWN_COMPUTE_SCROLL) {
		wrapper->have_custom_computeScroll = true;
	}

	g_signal_connect(wrapper, "notify::root", G_CALLBACK(root_changed_cb), NULL);
}

void wrapper_widget_set_layout_params(WrapperWidget *wrapper, int width, int height)
{
	wrapper->layout_width = width;
	wrapper->layout_height = height;
}

void wrapper_widget_set_background(WrapperWidget *wrapper, GdkPaintable *paintable)
{
	if (g_set_object(&wrapper->background, paintable))
		wrapper_widget_queue_draw(wrapper);
}

void wrapper_widget_set_foreground(WrapperWidget *wrapper, GdkPaintable *paintable)
{
	if (g_set_object(&wrapper->foreground, paintable))
		wrapper_widget_queue_draw(wrapper);
}

void wrapper_widget_draw(WrapperWidget *wrapper, GdkPaintable *paintable, GtkSnapshot *snapshot)
{
	if (!paintable)
		return;
	/* most views are not allocated a size by GTK, and the root is not placed by Android's layout */
	int width = wrapper->real_width ? wrapper->real_width : gtk_widget_get_width(GTK_WIDGET(wrapper));
	int height = wrapper->real_height ? wrapper->real_height : gtk_widget_get_height(GTK_WIDGET(wrapper));
	gdk_paintable_snapshot(paintable, snapshot, width, height);
}

static gboolean on_touch_event_consume(GtkEventControllerLegacy *controller, GdkEvent *event)
{
	switch (gdk_event_get_event_type(event)) {
		case GDK_BUTTON_PRESS:
		case GDK_TOUCH_BEGIN:
		case GDK_BUTTON_RELEASE:
		case GDK_TOUCH_END:
		case GDK_MOTION_NOTIFY:
		case GDK_TOUCH_UPDATE:
			return TRUE;
		default:
			return FALSE;
	}
}

// Add default on touch listener, which just consumes all events to prevent bubbling to the parent
void wrapper_widget_consume_touch_events(WrapperWidget *wrapper)
{
	GtkEventController *old_controller = g_object_get_data(G_OBJECT(wrapper), "on_touch_listener");
	if (old_controller)
		return;
	GtkEventController *controller = GTK_EVENT_CONTROLLER(gtk_event_controller_legacy_new());
	g_signal_connect(controller, "event", G_CALLBACK(on_touch_event_consume), NULL);
	gtk_widget_add_controller(GTK_WIDGET(wrapper), controller);
	g_object_set_data(G_OBJECT(wrapper), "on_touch_listener", controller);
}
