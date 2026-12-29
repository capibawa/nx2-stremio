package android.opengl;

/*
 * There are no graphics for Java code. A player still makes a context, only to have a surface to hold on to while the
 * real one is not there: media3's PlaceholderSurface, when a film is left. It gets one that draws nothing. What is
 * called with it in GLES20 has nothing to do either, which is what the generated stand-ins do.
 */
public class EGL14 {
	public static final EGLDisplay EGL_NO_DISPLAY = new EGLDisplay();
	public static final EGLContext EGL_NO_CONTEXT = new EGLContext();
	public static final EGLSurface EGL_NO_SURFACE = new EGLSurface();

	public static EGLDisplay eglGetDisplay(int display) {
		return new EGLDisplay();
	}

	public static boolean eglInitialize(EGLDisplay display, int[] major, int major_offset, int[] minor, int minor_offset) {
		major[major_offset] = 1;
		minor[minor_offset] = 4;
		return true;
	}

	public static boolean eglChooseConfig(EGLDisplay display, int[] attrib_list, int attrib_list_offset, EGLConfig[] configs, int config_offset, int config_size, int[] num_config, int num_config_offset) {
		configs[config_offset] = new EGLConfig();
		num_config[num_config_offset] = 1;
		return true;
	}

	public static EGLContext eglCreateContext(EGLDisplay display, EGLConfig config, EGLContext share_context, int[] attrib_list, int attrib_list_offset) {
		return new EGLContext();
	}

	public static EGLSurface eglCreatePbufferSurface(EGLDisplay display, EGLConfig config, int[] attrib_list, int attrib_list_offset) {
		return new EGLSurface();
	}

	public static boolean eglMakeCurrent(EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context) {
		return true;
	}

	public static boolean eglDestroySurface(EGLDisplay display, EGLSurface surface) {
		return true;
	}

	public static boolean eglDestroyContext(EGLDisplay display, EGLContext context) {
		return true;
	}

	public static boolean eglReleaseThread() {
		return true;
	}

	public static boolean eglTerminate(EGLDisplay display) {
		return true;
	}
}
