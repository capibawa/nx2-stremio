#include <stdio.h>

#include <EGL/egl.h>

/* gx has one surface and draws the whole screen on it itself. Told so here, VLC falls back to pictures (ANativeWindow_lock). */
EGLDisplay bionic_eglGetDisplay(EGLNativeDisplayType native_display)
{
	fprintf(stderr, "eglGetDisplay: apps cannot draw with GL here\n");
	return EGL_NO_DISPLAY;
}
