/* screen.c - the window and its video on the screen, with GLES. */
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"
#include "pace.h"
#include "picture.h"
#include "update.h"
#include "video.h"
#include "wl.h"

/*
 * The screen once the console has given it up: one picture at a time, drawn
 * as a texture over the whole of it. With GLES like the guest's own graphics:
 * a plain libnx framebuffer made after the console is gone fails on its first
 * frame (seen on hardware). All of it happens on the thread that calls
 * screen_show() first.
 */
static EGLDisplay screen_display;
static EGLSurface screen_surface;
static GLint screen_see_through, screen_enlarged;
static GLuint screen_program;
static GLuint screen_textures[3];   /* the window, and the video's Y and UV */
static EGLint window_width = 1280, window_height = 720;
static int screen_ready;

static GLuint screen_link(const char *head, const char *vertex_source, const char *fragment_source)
{
	const char *sources[2][2] = { { head, vertex_source }, { head, fragment_source } };
	GLuint program = glCreateProgram();
	GLint linked = 0;

	for (int i = 0; i < 2; i++) {
		GLuint shader = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);

		glShaderSource(shader, 2, sources[i], NULL);
		glCompileShader(shader);
		glAttachShader(program, shader);
	}
	glBindAttribLocation(program, 0, "p");
	glLinkProgram(program);
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if (!linked) {
		char why[256] = "";

		glGetProgramInfoLog(program, sizeof(why), NULL, why);
		host_log("gx: a program for the screen does not link: %s\n", why);
	}
	return program;
}

/* A texture at t. Enlarged (z is its size then, else 0) it follows a curve
 * through four of its dots each way (Catmull-Rom) and not a straight
 * line through two, which makes text and films soft on a TV of 4K. The
 * two in the middle are had with one look: nine looks, not sixteen. */
#define ENLARGE \
	"vec4 row(sampler2D s, vec3 x, float y, vec3 w) {\n" \
	"	return texture2D(s, vec2(x.x, y)) * w.x + texture2D(s, vec2(x.y, y)) * w.y + texture2D(s, vec2(x.z, y)) * w.z;\n" \
	"}\n" \
	"vec4 look(sampler2D s, vec2 t, vec2 z) {\n" \
	"	if (z.x == 0.0)\n" \
	"		return texture2D(s, t);\n" \
	"	vec2 f = fract(t * z - 0.5), a = t * z - f;\n" \
	"	vec2 w0 = f * (f * (1.0 - 0.5 * f) - 0.5), w3 = f * f * (0.5 * f - 0.5), w = 1.0 - w0 - w3;\n" \
	"	vec2 t0 = (a - 1.0) / z, t1 = (a + f * (0.5 + f * (2.0 - 1.5 * f)) / w) / z, t3 = (a + 2.0) / z;\n" \
	"	vec3 x = vec3(t0.x, t1.x, t3.x), wx = vec3(w0.x, w.x, w3.x);\n" \
	"	return clamp(row(s, x, t0.y, wx) * w0.y + row(s, x, t1.y, wx) * w.y + row(s, x, t3.y, wx) * w3.y, 0.0, 1.0);\n" \
	"}\n"
/* The video, at a place given by its left, bottom, right and top edge, turned
 * back by w to where its picture is. With HDR the whole screen, and t is
 * outside of 0 to 1 where the video is not. */
static const char video_vertex_source[] =
	"attribute vec2 p; uniform vec4 r; uniform mat2 w; varying highp vec2 t;\n"
	"#ifdef HDR\n"
	"varying highp vec2 ts;\n"
	"void main() {\n"
	"	vec2 v = (2.0 * p - r.xy - r.zw) / (r.zw - r.xy);\n"
	"	t = w * vec2(v.x, -v.y) * 0.5 + 0.5;\n"
	"	ts = vec2(p.x, -p.y) * 0.5 + 0.5;\n"
	"	gl_Position = vec4(p, 0.0, 1.0);\n"
	"}\n"
	"#else\n"
	"void main() { t = w * vec2(p.x, -p.y) * 0.5 + 0.5; gl_Position = vec4(mix(r.xy, r.zw, p * 0.5 + 0.5), 0.0, 1.0); }\n"
	"#endif\n";
/* k says how the colours are coded: 0 as the screen shows them, 1 as PQ
 * (HDR10), 2 as HLG, 3 with a TV's gamma. All but 0 are made light first,
 * of which 1 is the white of an ordinary picture (203 nits, ITU-R
 * BT.2408), brought into the screen's colours with g, and what is
 * brighter than the screen can be (peak) is pressed together: it stays as it
 * is up to 0.6 of that, and 1000 nits (h, of 0.6 to 1) become the peak, if
 * they are more than that.
 * With DOVI, for Dolby Vision's profile 5, struct dovi says how Y, U and V are
 * bent before m; its numbers count the ends of 10 bits, a picture's those of 8.
 * With HDR the whole screen is made at once, the window s over the video: what
 * it writes is not colours but the bits of RGB10A2, which the GPU cannot blend.
 * They are blended as on a screen without HDR, with a gamma of 2.2, and then
 * coded as PQ, where 1 becomes the screen's white. */
static const char video_fragment_source[] =
	"precision highp float; uniform sampler2D y, c; uniform mat3 m, g; uniform vec3 o; uniform float k, peak; uniform vec2 z; varying vec2 t;\n"
	ENLARGE
	"vec3 light(vec3 e) {\n"
	"	if (k == 1.0) {\n"
	"		vec3 p = pow(e, vec3(1.0 / 78.84375));\n"
	"		return 10000.0 / 203.0 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1.0 / 0.1593017578125));\n"
	"	}\n"
	"	if (k == 2.0) {\n"
	"		vec3 l = mix(e * e / 3.0, (exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12.0, step(0.5, e));\n"
	"		return 1000.0 / 203.0 * pow(dot(l, vec3(0.2627, 0.678, 0.0593)), 0.2) * l;\n"
	"	}\n"
	"	return pow(e, vec3(2.2));\n"
	"}\n"
	"#ifdef DOVI\n"
	"uniform vec4 bends[24], mixes[18]; uniform vec3 mixed;\n"
	"#define MIX(i) (mixes[i].x + dot(mixes[i].yzw, v) + dot(mixes[i + 1], w) + dot(mixes[i + 2].yzw, v * v) + dot(mixes[i + 3], w * w)"
	" + dot(mixes[i + 4].yzw, v * v * v) + dot(mixes[i + 5], w * w * w))\n"
	"vec3 bend(vec3 v) {\n"
	"	v = min(v * (1020.0 / 1023.0), 1.0);\n"
	"	vec4 w = vec4(v.xxy * v.yzz, v.x * v.y * v.z), y = bends[0], u = bends[8], c = bends[16];\n"
	"	for (int i = 1; i < 8; i++) {\n"
	"		if (v.x >= bends[i].x) y = bends[i];\n"
	"		if (v.y >= bends[8 + i].x) u = bends[8 + i];\n"
	"		if (v.z >= bends[16 + i].x) c = bends[16 + i];\n"
	"	}\n"
	"	vec3 bent = vec3(y.y, u.y, c.y) + v * (vec3(y.z, u.z, c.z) + v * vec3(y.w, u.w, c.w));\n"
	"	return clamp(mix(bent, vec3(MIX(0), MIX(6), MIX(12)), mixed), 0.0, 1.0);\n"
	"}\n"
	"#else\n"
	"#define bend(v) v\n"
	"#endif\n"
	"vec3 film() {\n"
	"	vec3 e = m * (bend(vec3(look(y, t, z).r, texture2D(c, t).ra)) - o);\n"
	"	if (k == 0.0)\n"
	"		return e;\n"
	"	vec3 l = max(g * light(clamp(e, 0.0, 1.0)), 0.0);\n"
	"	float x = max(max(l.r, l.g), l.b) / peak, s = (x - 0.6) / 0.4, h = max((1000.0 / 203.0 / peak - 0.6) / 0.4, 1.0);\n"
	"	if (k != 3.0 && s > 0.0)\n"
	"		l *= (0.6 + 0.4 * s * (1.0 + s / (h * h)) / (1.0 + s)) / x;\n"
	"	return pow(min(l, peak), vec3(1.0 / 2.2));\n"
	"}\n"
	"#ifdef HDR\n"
	"uniform sampler2D s; uniform vec2 zs; uniform float white; varying vec2 ts;\n"
	"const mat3 to_bt2020 = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956);\n"
	"void main() {\n"
	"	vec4 over = look(s, ts, zs).bgra;\n"
	"	vec2 away = abs(t - 0.5);\n"
	"	vec3 e = max(away.x, away.y) > 0.5 ? vec3(0.0) : max(film(), 0.0);\n"
	"	if (over.a > 0.0)\n"
	"		e = mix(e, pow(to_bt2020 * pow(min(over.rgb / over.a, 1.0), vec3(2.2)), vec3(1.0 / 2.2)), over.a);\n"
	"	vec3 p = pow(pow(e, vec3(2.2)) * white / 10000.0, vec3(0.1593017578125));\n"
	"	vec3 n = floor(1023.0 * pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375)) + 0.5);\n"
	"	gl_FragColor = vec4(mod(n.r, 256.0), floor(n.r / 256.0) + 4.0 * mod(n.g, 64.0),\n"
	"			    floor(n.g / 64.0) + 16.0 * mod(n.b, 16.0), floor(n.b / 16.0) + 192.0) / 255.0;\n"
	"}\n"
	"#else\n"
	"void main() { gl_FragColor = vec4(film(), 1.0); }\n"
	"#endif\n";

static struct video_shader {
	GLuint program;
	GLint place, turn, matrix, offset, kind, gamut, peak, enlarged, bends, mixes, mixed;
	GLint window_enlarged, white;
} video_shaders[2][2];   /* for Dolby Vision, for a screen with HDR: made when there is some */

static const struct video_shader *video_shader(int dovi, int hdr)
{
	struct video_shader *s = &video_shaders[dovi][hdr];
	char head[32];
	GLuint p = s->program;

	if (p)
		return s;
	snprintf(head, sizeof(head), "%s%s", dovi ? "#define DOVI\n" : "", hdr ? "#define HDR\n" : "");
	s->program = p = screen_link(head, video_vertex_source, video_fragment_source);
	s->place = glGetUniformLocation(p, "r");
	s->turn = glGetUniformLocation(p, "w");
	s->matrix = glGetUniformLocation(p, "m");
	s->offset = glGetUniformLocation(p, "o");
	s->kind = glGetUniformLocation(p, "k");
	s->gamut = glGetUniformLocation(p, "g");
	s->peak = glGetUniformLocation(p, "peak");
	s->enlarged = glGetUniformLocation(p, "z");
	s->bends = glGetUniformLocation(p, "bends");
	s->mixes = glGetUniformLocation(p, "mixes");
	s->mixed = glGetUniformLocation(p, "mixed");
	s->window_enlarged = glGetUniformLocation(p, "zs");
	s->white = glGetUniformLocation(p, "white");
	glUseProgram(p);
	glUniform1i(glGetUniformLocation(p, "y"), 0);
	glUniform1i(glGetUniformLocation(p, "c"), 1);
	glUniform1i(glGetUniformLocation(p, "s"), 2);
	return s;
}

/*
 * The window has the screen's size, also when that changes (the dock). By
 * itself it has 1280 x 720, which the console stretches. Nothing of ours has
 * drawn pictures as large as a TV of 4K before: should they end the program or
 * be refused, a TV gets 1920 x 1080.
 */
#define LARGE_SCREEN "large-screen"
#define LARGE_PICTURES 30              /* when so many were shown, all is well */

static enum { NO_LARGE_YET, LARGE_ON_TRIAL, LARGE_IS_FINE, NO_LARGE } large_screen;
static Result present_refused;         /* __wrap_vi2PresentLayer() */

static void size_window(void)
{
	NWindow *window = nwindowGetDefault();
	Result rc;

	if (large_screen != NO_LARGE) {
		rc = nwindowSetModeDimensions(window, 1920, 1080, 0, 0);   /* 0: as the TV is given */
		if (R_SUCCEEDED(rc))
			return;
		host_log("gx: screen: the size of a TV's is not known (%#x)\n", rc);
		large_screen = NO_LARGE;
	}
	rc = nwindowSetDimensions(window, 1920, 1080);
	if (R_FAILED(rc))
		host_log("gx: screen: the window stays small (%#x)\n", rc);
}

static u32 shown_width, shown_height;  /* of the window, at the last picture */

static int window_is_new(void)
{
	u32 width = 0, height = 0;

	/* The trial needs its pictures even while the app draws none: closed
	 * before its end, the program would leave a TV at 1080p from then on. */
	if (large_screen == LARGE_ON_TRIAL)
		return 1;
	nwindowGetDimensions(nwindowGetDefault(), &width, &height);
	return width != shown_width || height != shown_height;
}

/* Whether the window has another size from here. */
static int window_changed(void)
{
	static int large_pictures;
	Result refused = __atomic_load_n(&present_refused, __ATOMIC_RELAXED);
	u32 width = 0, height = 0;

	if (large_screen == LARGE_ON_TRIAL && R_FAILED(refused)) {
		host_log("gx: screen: pictures of %ux%u are refused (%#x)\n", shown_width, shown_height, refused);
		large_screen = NO_LARGE;   /* the trial's file stays, for the next start */
		size_window();
	}
	nwindowGetDimensions(nwindowGetDefault(), &width, &height);
	if (large_screen == LARGE_ON_TRIAL && (width <= 1920 || ++large_pictures == LARGE_PICTURES)) {
		host_trial_end(LARGE_SCREEN);
		large_screen = width > 1920 ? LARGE_IS_FINE : NO_LARGE_YET;
	}
	if (width == shown_width && height == shown_height)
		return 0;
	host_log("gx: screen: it has %ux%u\n", width, height);
	if (width > 1920 && large_screen == NO_LARGE_YET) {
		host_trial_begin(LARGE_SCREEN);
		large_screen = LARGE_ON_TRIAL;
		large_pictures = 0;
		__atomic_store_n(&present_refused, 0, __ATOMIC_RELAXED);
	}
	shown_width = width;
	shown_height = height;
	return 1;
}

/*
 * Before each picture, once fill_window() knows how large it is: whether it
 * can be shown. The library takes a new size of the window only some pictures
 * later (it notices in a thread of its own), and what is drawn into the first
 * one of the new size is still as large as before: a corner of it all, or all
 * of it in a corner.
 */
static int picture_fits(void)
{
	static int patience;

	if (window_changed())
		patience = 30;
	if (!patience || (window_width == (EGLint)shown_width && window_height == (EGLint)shown_height))
		return 1;
	if (!--patience)
		host_log("gx: screen: pictures stay at %dx%d\n", window_width, window_height);
	return 0;
}

/*
 * HDR (HDR10's PQ in BT.2020) while a film has it and the screen too. The
 * graphics library only makes RGBA8 images for the window. RGB10A2 has four
 * bytes as well, so the images are made as those (__wrap_gsvCreateImage()) and
 * the shader writes its bits. That takes new images, and nothing of ours has
 * done it before: should it end the program, the next start does without.
 */
static int screen_hdr;                 /* the window's images are for HDR */
static float hdr_peak, hdr_white;      /* the screen's, in nits; no HDR if hdr_peak is 0 */

#define HDR_SCREEN "hdr-screen"
#define HDR_PICTURES 30                /* when so many were shown, all is well */

static enum { NO_HDR_YET, HDR_ON_TRIAL, HDR_IS_FINE, NO_HDR } hdr_state;
static int hdr_wanted;                 /* of the images made from now on */

Result __real_gsvCreateImage(const GsvImageLayout *layout, u32 memory, u32 *image);
Result __wrap_gsvCreateImage(const GsvImageLayout *layout, u32 memory, u32 *image)
{
	enum { RGB10A2_PQ = 4 };
	int hdr = __atomic_load_n(&hdr_wanted, __ATOMIC_RELAXED);
	GsvImageLayout mine = *layout;
	Result rc = 0;

	if (hdr) {
		mine.pixel_format = RGB10A2_PQ;
		rc = __real_gsvCreateImage(&mine, memory, image);
		if (R_FAILED(rc))
			host_log("gx: screen: no image for HDR (%#x)\n", rc);
	}
	/* Without an image the library would give up the window for good. */
	if (!hdr || R_FAILED(rc)) {
		hdr = 0;
		rc = __real_gsvCreateImage(layout, memory, image);
	}
	__atomic_store_n(&screen_hdr, hdr, __ATOMIC_RELAXED);
	return rc;
}

/* Which light the screen gives: that can change at any time (the dock). libounce
 * has no calls for these two commands of the display service. */
static void ask_light(void)
{
	enum { HDR_STATUS = 104, HDR_PAPER_WHITE = 105, IS_HDR = 2 };
	struct { u64 format; u16 peak, unknown[3]; } status = { 0 };
	static u64 asked;
	u16 white = 0;
	Vi2Display *display;
	float peak = 0;

	if (asked && host_now_ns() - asked < 1000000000ULL)
		return;
	asked = host_now_ns();
	if (R_SUCCEEDED(nwindowGetVi2Display(nwindowGetDefault(), &display)) &&
	    R_SUCCEEDED(tipcDispatchInOut(vi2GetServiceSession(), HDR_STATUS, display->name, status)) &&
	    R_SUCCEEDED(tipcDispatchInOut(vi2GetServiceSession(), HDR_PAPER_WHITE, display->name, white)) &&
	    status.format == IS_HDR && white && status.peak > white)
		peak = status.peak;
	if (peak != hdr_peak || (peak && white != hdr_white))
		host_log("gx: screen: HDR %s (format %lu), %u nits at most, white %u\n", peak ? "yes" : "no", status.format, status.peak, white);
	hdr_peak = peak;
	hdr_white = white;
}

/* The library makes new images when the swap interval changes, and the old ones
 * stay on the screen until the first of them is shown. A new EGL surface would
 * get the old ones: they stay with the window while its context holds any. */
static void new_images(int hdr)
{
	__atomic_store_n(&hdr_wanted, hdr, __ATOMIC_RELAXED);
	glFinish();   /* images that the GPU still uses would never be freed */
	eglSwapInterval(screen_display, 0);
	eglSwapInterval(screen_display, 1);
}

/* Before each picture that is shown: the images that it needs. */
static void choose_light(const struct picture *video)
{
	static int pictures;
	int film = video && (video->has_dovi || video->colours.transfer == GX_PQ || video->colours.transfer == GX_HLG);
	Result refused = __atomic_load_n(&present_refused, __ATOMIC_RELAXED);
	int hdr;

	if (!screen_hdr && (hdr_state == NO_HDR || !film))
		return;
	ask_light();
	if (screen_hdr && R_FAILED(refused)) {
		host_log("gx: screen: pictures with HDR are refused (%#x)\n", refused);
		hdr_state = NO_HDR;   /* the trial's file stays, for the next start */
	} else if (hdr_state == HDR_ON_TRIAL && ++pictures == HDR_PICTURES) {
		host_trial_end(HDR_SCREEN);
		hdr_state = HDR_IS_FINE;
	}
	hdr = hdr_state != NO_HDR && hdr_peak && film;
	if (hdr == screen_hdr)
		return;
	if (hdr && hdr_state == NO_HDR_YET) {
		if (!host_trial_begin(HDR_SCREEN)) {
			hdr_state = NO_HDR;
			return;
		}
		hdr_state = HDR_ON_TRIAL;
		pictures = 0;
	}
	if (hdr)
		__atomic_store_n(&present_refused, 0, __ATOMIC_RELAXED);
	if (!hdr && hdr_state == HDR_ON_TRIAL) {   /* a film that ended at once */
		host_trial_end(HDR_SCREEN);
		hdr_state = NO_HDR_YET;
	}
	new_images(hdr);
	if (hdr && !screen_hdr) {
		hdr_state = NO_HDR;
		new_images(0);
	}
	host_log("gx: screen: %s HDR\n", screen_hdr ? "with" : "without");
}

/* The first picture after the start screen comes out of the dark that this
 * one went into, while the GPU was opened. */
#define APPEARS_NS 250000000ULL
static int appears;
static u64 dark_since;

int host_screen_changed(void)
{
	return screen_ready && (appears || window_is_new());
}

/* How much of its light a picture gets now. */
static float light_now(void)
{
	static u64 since;
	u64 now = host_now_ns();

	if (!appears)
		return 1;
	if (!since) {
		since = now;
		host_log("gx: screen: dark for %lu ms after the start screen\n", (unsigned long)((now - dark_since) / 1000000));
	}
	appears = now - since < APPEARS_NS;
	return appears ? (float)(now - since) / APPEARS_NS : 1;
}

static int screen_open(void)
{
	static const char vertex_source[] =
		"attribute vec2 p; varying highp vec2 t;\n"
		"void main() { t = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); gl_Position = vec4(p, 0.0, 1.0); }\n";
	/* b is 1 for pixels that come blue first (a Wayland client's), o if what
	 * is behind them is to be seen. */
	static const char fragment_source[] =
		"precision highp float; uniform sampler2D s; uniform float o; uniform vec2 z; varying vec2 t;\n"
		ENLARGE
		"void main() { vec4 c = look(s, t, z); gl_FragColor = vec4(c.bgr, mix(1.0, c.a, o)); }\n";
	static const GLfloat corners[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
	static const EGLint config_attribs[] = {
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE,
	};
	static const EGLint context_attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext context;
	EGLConfig config;
	EGLint count = 0;

	appears = nx_console_on == SCREEN_START;
	nx_console_off();
	dark_since = host_now_ns();

	screen_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (!eglInitialize(screen_display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(screen_display, config_attribs, &config, 1, &count) || count < 1) {
		host_log("gx: no EGL for the screen (%#x)\n", eglGetError());
		return -1;
	}
	if (nx_trial_failed(LARGE_SCREEN))
		large_screen = NO_LARGE;
	size_window();
	window_changed();
	screen_surface = eglCreateWindowSurface(screen_display, config, nwindowGetDefault(), NULL);
	context = eglCreateContext(screen_display, config, EGL_NO_CONTEXT, context_attribs);
	if (screen_surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT ||
	    !eglMakeCurrent(screen_display, screen_surface, screen_surface, context)) {
		host_log("gx: no EGL surface for the screen (%#x)\n", eglGetError());
		return -1;
	}

	video_shader(0, 0);
	screen_program = screen_link("", vertex_source, fragment_source);
	glUseProgram(screen_program);
	screen_see_through = glGetUniformLocation(screen_program, "o");
	screen_enlarged = glGetUniformLocation(screen_program, "z");
	glGenTextures(3, screen_textures);
	for (int i = 0; i < 3; i++) {
		glBindTexture(GL_TEXTURE_2D, screen_textures[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
	glEnableVertexAttribArray(0);
	return 0;
}

/* All of the window, whatever its size: the library has the new one with the
 * first command of a picture. */
static void fill_window(void)
{
	static EGLint was_width, was_height;

	eglQuerySurface(screen_display, screen_surface, EGL_WIDTH, &window_width);
	eglQuerySurface(screen_display, screen_surface, EGL_HEIGHT, &window_height);
	if (window_width == was_width && window_height == was_height)
		return;
	glViewport(0, 0, window_width, window_height);
	host_log("gx: screen: pictures of %dx%d\n", window_width, window_height);
	was_width = window_width;
	was_height = window_height;
}

/* For a texture of this size on so many of the window's dots across. */
static void set_enlarged(GLint uniform, int width, int height, float across)
{
	int enlarged = across > width;

	glUniform2f(uniform, enlarged ? width : 0, enlarged ? height : 0);
}

/* Draws a picture of a video where it belongs; with HDR all of the screen, the
 * window too, whose texture has this size. */
static void draw_video(const struct picture *v, int window_texture_width, int window_texture_height)
{
	static unsigned drawn;
	int fresh = v->serial != drawn;
	const struct gx_colours *c = &v->colours;
	const struct dovi *dovi = v->has_dovi ? &v->dovi : NULL;
	const struct video_shader *to = video_shader(v->has_dovi, screen_hdr);
	int bt2020 = c->space == GX_BT2020 || c->space == GX_BT2020_CL;
	int wide = c->primaries == GX_BT2020;
	float kr = bt2020 ? 0.2627f : c->space == GX_BT709 ? 0.2126f : 0.299f;
	float kb = bt2020 ? 0.0593f : c->space == GX_BT709 ? 0.0722f : 0.114f;
	float kg = 1 - kr - kb;
	float ys = c->full_range ? 1 : 255 / 219.0f, cs = c->full_range ? 1 : 255 / 224.0f;
	/* A column each for Y, U and V. */
	const GLfloat matrix[9] = {
		ys, ys, ys,
		0, -2 * kb * (1 - kb) / kg * cs, 2 * (1 - kb) * cs,
		2 * (1 - kr) * cs, -2 * kr * (1 - kr) / kg * cs, 0,
	};
	/* BT.2020's red, green and blue in BT.709's, and the other way. The
	 * screen's are BT.2020's with HDR, else BT.709's. */
	static const GLfloat same[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	static const GLfloat to_bt709[9] = {
		1.6605f, -0.1246f, -0.0182f, -0.5876f, 1.1329f, -0.1006f, -0.0728f, -0.0083f, 1.1187f,
	};
	static const GLfloat to_bt2020[9] = {
		0.6274f, 0.0691f, 0.0164f, 0.3293f, 0.9195f, 0.0880f, 0.0433f, 0.0114f, 0.8956f,
	};
	const GLfloat *from_bt2020 = screen_hdr ? same : to_bt709, *from_bt709 = screen_hdr ? to_bt2020 : same;

	/* Of the angle that it is turned by, and how much of the window its rows take. */
	GLfloat cosine = (1 - v->turned) % 2, sine = (2 - v->turned) % 2;
	float across = v->turned % 2 ? (float)(v->bottom - v->top) * window_height / WL_SCREEN_HEIGHT :
				       (float)(v->right - v->left) * window_width / WL_SCREEN_WIDTH;

	drawn = v->serial;
	glUseProgram(to->program);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, screen_textures[2]);
	if (fresh)
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, v->width / 2, v->height / 2, 0,
			     GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, v->y + (size_t)v->width * v->height);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, screen_textures[1]);
	if (fresh)
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, v->width, v->height, 0,
			     GL_LUMINANCE, GL_UNSIGNED_BYTE, v->y);
	glUniform4f(to->place, v->left * 2.0f / WL_SCREEN_WIDTH - 1, 1 - v->bottom * 2.0f / WL_SCREEN_HEIGHT,
		    v->right * 2.0f / WL_SCREEN_WIDTH - 1, 1 - v->top * 2.0f / WL_SCREEN_HEIGHT);
	glUniformMatrix2fv(to->turn, 1, GL_FALSE, (GLfloat[]){ cosine, -sine, sine, cosine });
	if (dovi) {
		GLfloat gamut[9] = { 0 };

		for (int i = 0; i < 9; i++) {
			for (int k = 0; k < 3; k++)
				gamut[i] += from_bt2020[3 * k + i % 3] * dovi->to_bt2020[i / 3 * 3 + k];
		}
		glUniformMatrix3fv(to->matrix, 1, GL_FALSE, dovi->to_eye);
		glUniform3fv(to->offset, 1, dovi->offset);
		glUniform1f(to->kind, 1);
		glUniformMatrix3fv(to->gamut, 1, GL_FALSE, gamut);
		glUniform4fv(to->bends, 24, dovi->bends[0][0]);
		glUniform4fv(to->mixes, 18, dovi->mixes[0][0]);
		glUniform3fv(to->mixed, 1, dovi->mixed);
	} else {
		glUniformMatrix3fv(to->matrix, 1, GL_FALSE, matrix);
		glUniform3f(to->offset, c->full_range ? 0 : 16 / 255.0f, 128 / 255.0f, 128 / 255.0f);
		glUniform1f(to->kind, c->transfer == GX_PQ ? 1 : c->transfer == GX_HLG ? 2 : wide ? 3 : 0);
		glUniformMatrix3fv(to->gamut, 1, GL_FALSE, wide ? from_bt2020 : from_bt709);
	}
	glUniform1f(to->peak, screen_hdr ? hdr_peak / hdr_white : 1);
	set_enlarged(to->enlarged, v->width, v->height, across);
	if (screen_hdr) {
		glUniform1f(to->white, hdr_white);
		set_enlarged(to->window_enlarged, window_texture_width, window_texture_height, window_width);
		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, screen_textures[0]);
		glActiveTexture(GL_TEXTURE0);
	}
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glUseProgram(screen_program);
	glBindTexture(GL_TEXTURE_2D, screen_textures[0]);
}

/* Shows pixels of four bytes, blue first (NULL: those of last time), over a
 * video if there is one; not yet if now is 0. Of a picture as large as the
 * last only the rows from top to before bottom are taken. The time that took,
 * in nanoseconds. */
static u64 screen_show(const u8 *pixels, int width, int height, int top, int bottom, int now,
		       const struct picture *video)
{
	static int texture_width, texture_height;
	u64 copying = 0;

	if (!screen_ready) {
		int failed;

		nx_opening_screen = threadGetCurHandle();
		failed = screen_open();
		nx_opening_screen = 0;
		if (failed)
			return 0;
		screen_ready = 1;
		update_watch();
	}
	if (now)   /* else the film comes with the next picture */
		choose_light(video);
	glUseProgram(screen_program);
	glBindTexture(GL_TEXTURE_2D, screen_textures[0]);
	glUniform1f(screen_see_through, video ? 1.0f : 0.0f);
	if (pixels) {
		u64 start = host_now_ns();

		if (width != texture_width || height != texture_height || bottom - top == height)
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		else
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, top, width, bottom - top, GL_RGBA, GL_UNSIGNED_BYTE,
					pixels + (size_t)top * width * 4);
		texture_width = width;
		texture_height = height;
		copying = host_now_ns() - start;
	}
	if (!now)
		return copying;
	for (;;) {
		glClearColor(0, 0, 0, screen_hdr ? 192 / 255.0f : 1);   /* with HDR blue has the other bits */
		glClear(GL_COLOR_BUFFER_BIT);
		fill_window();
		if (picture_fits())
			break;
		eglSwapBuffers(screen_display, screen_surface);
	}
	if (video)
		draw_video(video, texture_width, texture_height);
	if (!screen_hdr) {   /* else the window went with the video */
		float light;

		if (video) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		} else if ((light = light_now()) < 1) {
			glEnable(GL_BLEND);
			glBlendColor(0, 0, 0, light);
			glBlendFunc(GL_CONSTANT_ALPHA, GL_ZERO);
		}
		set_enlarged(screen_enlarged, texture_width, texture_height, window_width);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glDisable(GL_BLEND);
	}
	eglSwapBuffers(screen_display, screen_surface);
	return copying;
}

/* Whether a picture has one colour only. */
static int is_empty(const uint8_t *pixels, int width, int height, int stride)
{
	for (int y = 0; y < height; y++, pixels += stride)
		if (memcmp(pixels, pixels + 4, (width - 1) * 4) || (y && memcmp(pixels, pixels - stride, 4)))
			return 0;
	return 1;
}

/* The window's picture (wl.c): its pixels as they are. */
uint64_t host_present(const uint8_t *pixels, int width, int height, int stride, int top, int bottom,
		      const struct picture *video, int now)
{
	static u8 *packed;
	static int room;

	/* The start screen stays until there is something to see. */
	if (nx_console_on == SCREEN_START && (!pixels || is_empty(pixels, width, height, stride)))
		return 0;
	if (pixels && stride != width * 4) {
		/* GLES 2 takes rows that follow each other. */
		if (width * height * 4 > room) {
			free(packed);
			room = width * height * 4;
			packed = malloc(room);
		}
		if (!packed)
			return 0;
		for (int y = 0; y < height; y++)
			memcpy(packed + (size_t)y * width * 4, pixels + (size_t)y * stride, width * 4);
		pixels = packed;
	}
	return screen_show(pixels, width, height, top, bottom, now, video);
}

/*
 * When the pictures of a video really come on the screen, for pace.c. The
 * system says when the screen lets go of a picture, which is when the next one
 * takes its place.
 */
static struct {
	Mutex lock;
	CondVar more;
	struct {
		Vi2Dependency before;   /* reached when this one is on the screen */
		u64 given;
	} pictures[8];
	unsigned in, out;
} watched;

static u32 screen_hz;                   /* its pictures per second, at most */

/* Which screen it is: that can change at any time (the dock). */
static void ask_screen(void)
{
	static u32 was_hz;
	static bool was_variable;
	static Result was;
	Vi2DisplayModeCapability can = { 0 };
	Vi2Display *display;
	bool variable = false;
	u32 hz = 0;
	Result rc = nwindowGetVi2Display(nwindowGetDefault(), &display);

	if (R_SUCCEEDED(rc))
		rc = vi2QueryDisplayRefreshRate(display, &hz, &variable);
	if (R_FAILED(rc)) {
		if (rc != was)
			host_log("gx: screen: its pictures per second are not known (%#x)\n", rc);
	} else if (hz != was_hz || variable != was_variable) {
		u32 level = 0;

		pace_screen(hz, variable);
		__atomic_store_n(&screen_hz, hz, __ATOMIC_RELAXED);
		vi2QueryDisplayModeCapability(display, &can);
		vi2QueryDisplayBufferMaxResolution(display, &level);
		host_log("gx: screen: it could do %#lx, %#lx (1: 60, 2: 120, the top bit: at any time), HDR %#lx, pictures of level %u\n",
			 can.refresh_rates, can.refresh_rates_secondary, can.hdr_output_formats, level);
		was_hz = hz;
		was_variable = variable;
	}
	was = rc;
}

static void watch_screen(void *arg)
{
	GsvSync sync;
	Result rc = gsvOpenSync(&sync);
	u64 asked = 0;

	(void)arg;
	if (R_FAILED(rc))
		host_log("gx: screen: when it shows a picture is not known (%#x)\n", rc);
	for (;;) {
		Vi2Dependency before;
		bool shown = false;
		u64 given, start;

		mutexLock(&watched.lock);
		while (watched.in == watched.out)
			condvarWait(&watched.more, &watched.lock);
		before = watched.pictures[watched.out % 8].before;
		given = watched.pictures[watched.out % 8].given;
		watched.out++;
		mutexUnlock(&watched.lock);
		start = host_now_ns();
		if (!asked || start - asked > 1000000000ULL) {
			ask_screen();
			asked = start;
		}
		while (R_SUCCEEDED(rc) && !shown && host_now_ns() - start < 200000000ULL) {
			rc = gsvSyncCheckNative(&sync, &before, &shown);
			if (R_FAILED(rc))
				host_log("gx: screen: when it shows a picture is not known any more (%#x)\n", rc);
			else if (!shown)
				svcSleepThread(250000);
		}
		pace_shown(given, shown ? host_now_ns() : 0);
	}
}

/* Each picture goes to the screen through this (build-nx.sh: --wrap). */
Result __real_vi2PresentLayer(Vi2Layer *layer, u8 slot, u32 image, const Vi2PresentOptions *options,
			      const Vi2Dependency *producer, u64 *slots, Vi2Dependency *release);
Result __wrap_vi2PresentLayer(Vi2Layer *layer, u8 slot, u32 image, const Vi2PresentOptions *options,
			      const Vi2Dependency *producer, u64 *slots, Vi2Dependency *release)
{
	static enum { NOT_YET, ASKED, WATCHING, FAILED } state;
	static Vi2Dependency before;
	static Thread thread;
	int film = picture_time() && host_now_ns() - picture_time() < 1000000000ULL;
	u32 hz = __atomic_load_n(&screen_hz, __ATOMIC_RELAXED);
	Vi2PresentOptions soon = *options;
	Vi2Dependency mine;
	Vi2Display *display;
	Result rc;

	/* The window keeps every picture on the screen for a sixtieth of a
	 * second. One of a film that came sooner after one of the menus had to
	 * wait for that, and the film stuttered whenever they were there. */
	if (film && hz > 60) {
		soon.interval_numerator = 1;
		soon.interval_denominator = hz;
	}
	rc = __real_vi2PresentLayer(layer, slot, image, &soon, producer, slots, &mine);
	if (release)
		*release = mine;
	if (R_FAILED(rc)) {
		__atomic_store_n(&present_refused, rc, __ATOMIC_RELAXED);
		return rc;
	}
	if (state == NOT_YET) {
		/* The Switch 2's own screen can show 120 pictures a second, and
		 * then each when it is there. The window's still come 60 times a
		 * second: libounce asks for no more. */
		Result asked = nwindowGetVi2Display(nwindowGetDefault(), &display);

		if (R_SUCCEEDED(asked))
			asked = vi2SetDisplay120HzCapability(display, true);
		if (R_FAILED(asked))
			host_log("gx: screen: 120 pictures a second cannot be asked for (%#x)\n", asked);
		state = ASKED;
	}
	if (state != FAILED && film) {
		if (state == ASKED) {
			Result made = threadCreate(&thread, watch_screen, NULL, NULL, 0x8000, 0x2B, -2);

			if (R_SUCCEEDED(made)) {
				svcSetThreadCoreMask(thread.handle, -3, nx_cores);
				nx_know_thread(thread.handle, "screen");
				made = threadStart(&thread);
			}
			if (R_FAILED(made))
				host_log("gx: screen: no thread to watch it (%#x)\n", made);
			state = R_SUCCEEDED(made) ? WATCHING : FAILED;
		}
		mutexLock(&watched.lock);
		if (state == WATCHING && watched.in - watched.out < 8) {
			watched.pictures[watched.in % 8].before = before;
			watched.pictures[watched.in++ % 8].given = host_now_ns();
			pace_given();
			condvarWakeOne(&watched.more);
		}
		mutexUnlock(&watched.lock);
	}
	before = mine;
	return rc;
}
