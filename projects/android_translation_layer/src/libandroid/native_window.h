
#include <EGL/egl.h>
#include <GL/gl.h>
#include <X11/Xlib.h>
#include <gtk/gtk.h>
#include <gxhost.h>
#include <jni.h>
#include <stdbool.h>

struct ANativeWindow {
	/* As in Android's own system/window.h: NextLib calls perform() past the functions of the NDK. */
	void *android[19];
	int (*perform)(struct ANativeWindow *window, int operation, ...);
	void *more_android[4];

	EGLNativeWindowType egl_window;
	GtkWidget *surface_view_widget;
	struct wl_display *wayland_display;
	struct wl_surface *wayland_surface;
	Display *x11_display;
	gulong resize_handler;
	int refcount;
	int width;
	int height;
	/* what the processor draws, see ANativeWindow_lock() */
	struct surface_place *place;
	int buffer_width;
	int buffer_height;
	int buffer_stride;
	int format;
	uint8_t *bits;
	size_t room;
	struct gx_picture planes; /* shown in place of the bits, if it has any */
};

/* The colours of what the app's FFmpeg decodes, for the pictures drawn with ANativeWindow_lock(): Android has no way to say
 * them that these players use. There is one video at a time. As FFmpeg numbers them, 0 if there is no video. */
void set_video_colours(int full_range, int space, int transfer, int primaries);
/* For whoever has the planes that would become RGB for the window whose bits are locked at `bits`: it takes them instead,
 * until ANativeWindow_unlockAndPost(). False if there is no such window. */
bool window_shows_planes(const uint8_t *bits, const struct gx_picture *planes);
struct ANativeWindow *ANativeWindow_fromSurface(JNIEnv *env, jobject surface);
EGLSurface bionic_eglCreateWindowSurface(EGLDisplay display, EGLConfig config, struct ANativeWindow *native_window, EGLint const *attrib_list);
EGLBoolean bionic_eglDestroySurface(EGLDisplay display, EGLSurface surface);
EGLDisplay bionic_eglGetDisplay(NativeDisplayType native_display);
EGLBoolean bionic_eglMakeCurrent(EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context);
EGLBoolean bionic_eglSwapBuffers(EGLDisplay display, EGLSurface surface);
void bionic_glBindFramebuffer(GLenum target, GLuint framebuffer);
void ANativeWindow_acquire(struct ANativeWindow *native_window);
void ANativeWindow_release(struct ANativeWindow *native_window);
