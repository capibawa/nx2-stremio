/*
 * start.c - the screen until the guest's window has a picture (host_present()): the
 * start screen, its questions, and the text console of the debug menu. Then text
 * only goes to the log.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"
#include "gxhost.h"
#include "overlay.h"

/* What of ours is on the screen; changed under nx_screen_lock. The start screen
 * is for a program with a window (-w), which takes its place; the log is then
 * in its file only. */
volatile int nx_console_on;
Mutex nx_screen_lock;

/* What the start screen says: the guest sets it (gx_start_say(),
 * gx_start_ask()), nx_display() draws it, the main thread answers. */
#define START_COMES_NS 350000000ULL
#define START_FADES_NS 150000000ULL
static Mutex start_lock;
static char start_text[400] = "Starting";
static long start_done = OVERLAY_START_WORKS;
static const char *start_buttons;   /* a line "A Try again" each; NULL: nothing is asked */
static volatile char start_answer;   /* the button pressed, or 0 */
static Framebuffer start_screen;
static volatile int start_ends;   /* 1: it is to fade out; 2: it has */

/* libounce's own (display/cpu_window.h). */
typedef struct CpuWindow CpuWindow;
CpuWindow *cpuwinGet(NWindow *window);
u32 cpuwinPixelOffset(u32 width, u32 x, u32 y);
Result cpuwinPresentImage(CpuWindow *window, u32 image);

/* framebufferEnd() converts all of the picture, dot by dot, which takes longer
 * than the screen shows one: this only what moves in it, unless it is whole.
 * Where a dot of the image is, is the sum of what its column and its row say;
 * blocks of 16 x 128 dots are 8 KB, one after another from the left. */
static void start_screen_show(const u32 *picture, u32 stride, int whole)
{
	enum { WIDTH = OVERLAY_START_WIDTH, HEIGHT = OVERLAY_START_HEIGHT, BLOCK = 128 };
	static u32 columns[WIDTH / 4], rows[HEIGHT];
	NWindow *window = start_screen.win;
	u8 *image = (u8 *)start_screen.buf + window->cur_slot * start_screen.fb_size;
	Result rc;

	if (!columns[1]) {
		for (int x = 0; x < WIDTH; x += 4)
			columns[x / 4] = cpuwinPixelOffset(WIDTH, x, 0);
		for (int y = 0; y < HEIGHT; y++)
			rows[y] = cpuwinPixelOffset(WIDTH, 0, y);
	}
	for (int top = 0; top < HEIGHT; top += BLOCK) {
		int widest = 0;

		for (int y = top; y < top + BLOCK && y < HEIGHT; y++) {
			int width = whole ? WIDTH : overlay_start_moves(y);

			for (int x = 0; x < width; x += 4)
				memcpy(image + rows[y] + columns[x / 4], picture + y * stride + x, 16);
			if (width > widest)
				widest = width;
		}
		armDCacheFlush(image + rows[top], widest * BLOCK * sizeof(u32));
	}
	rc = cpuwinPresentImage(cpuwinGet(window), window->cur_slot);
	if (R_FAILED(rc))
		diagAbortWithResult(rc);
}

/* The next picture of the start screen. It waits for the screen to take the last
 * one, which keeps the pace. */
static void start_screen_draw(void)
{
	static char drawn_text[sizeof(start_text)];
	static const char *drawn_buttons;
	static int drawn_brightness;
	static int behind;   /* how many of the two images lack more than what moves */
	static u64 clock, opened_at, ends_at, work, most;
	static unsigned count;
	const u64 frame = 1000000000 / 60;
	char text[sizeof(start_text)];
	const char *buttons;
	int brightness;
	long done;
	s64 late;
	u32 stride, *picture;
	u64 began;

	mutexLock(&start_lock);
	strcpy(text, start_text);
	done = start_done;
	buttons = start_buttons;
	mutexUnlock(&start_lock);
	if (buttons != drawn_buttons || strcmp(text, drawn_text)) {
		overlay_start_say(text, buttons);
		strcpy(drawn_text, text);
		drawn_buttons = buttons;
		behind = 2;
	}
	picture = framebufferBegin(&start_screen, &stride);
	stride /= sizeof(u32);
	/* In even steps, though the thread does not wake at the same moment of each. */
	began = host_now_ns();
	late = began - (clock + frame);
	clock += frame + (late < 100000000 ? late / 8 : late);
	if (!opened_at)
		opened_at = clock;
	if (start_ends && !ends_at)
		ends_at = clock;
	brightness = 256 * fminf(1, (float)(clock - opened_at) / START_COMES_NS) *
		     (ends_at ? fmaxf(0, 1 - (float)(clock - ends_at) / START_FADES_NS) : 1);
	if (brightness != drawn_brightness)
		behind = 2;
	drawn_brightness = brightness;

	overlay_start_draw(picture, stride, (clock - opened_at) / 1e9f, done, brightness, behind > 0);
	start_screen_show(picture, stride, behind > 0);
	if (behind)
		behind--;
	began = host_now_ns() - began;
	work += began;
	count++;
	if (began > most)
		most = began;
	if (ends_at && !brightness) {
		host_log("gx: start screen: %u pictures, %.1f ms of work for one, %.1f at most\n", count, work / count / 1e6, most / 1e6);
		start_ends = 2;
	}
}

/* In the place of the log. */
Result nx_start_screen_open(void)
{
	Result r;

	mutexLock(&nx_screen_lock);
	if (nx_console_on == SCREEN_LOG)
		consoleExit(NULL);
	/* As large as the Switch 2's own screen. */
	r = overlay_start_open() ? MAKERESULT(Module_Libnx, LibnxError_OutOfMemory) :
	    framebufferCreate(&start_screen, nwindowGetDefault(), OVERLAY_START_WIDTH, OVERLAY_START_HEIGHT, PIXEL_FORMAT_RGBA_8888, 2);
	if (R_SUCCEEDED(r))
		r = framebufferMakeLinear(&start_screen);
	nx_console_on = R_SUCCEEDED(r) ? SCREEN_START : SCREEN_GIVEN;
	mutexUnlock(&nx_screen_lock);
	return r;
}

static void screen_close(void)
{
	if (nx_console_on == SCREEN_LOG) {
		consoleExit(NULL);
	} else if (nx_console_on == SCREEN_START) {
		framebufferClose(&start_screen);
		overlay_start_close();
	}
	nx_console_on = SCREEN_GIVEN;
}

void nx_start_screen_set(const char *text, long done, const char *buttons)
{
	mutexLock(&start_lock);
	snprintf(start_text, sizeof(start_text), "%s", text);
	start_done = done;
	start_buttons = buttons;
	start_answer = 0;
	mutexUnlock(&start_lock);
}

/* The same buttons, another text. */
void nx_start_screen_progress(const char *text, long done)
{
	mutexLock(&start_lock);
	snprintf(start_text, sizeof(start_text), "%s", text);
	start_done = done;
	mutexUnlock(&start_lock);
}

/* One of the start screen's buttons was pressed: which, or 0. */
char nx_start_screen_pressed(PadState *pad)
{
	u64 down = padGetButtonsDown(pad);
	char pressed = down & HidNpadButton_A ? 'A' : down & HidNpadButton_B ? 'B' : down & HidNpadButton_Plus ? '+' : 0;

	mutexLock(&start_lock);
	for (const char *b = start_buttons; pressed && b; b = strchr(b, '\n') ? strchr(b, '\n') + 1 : NULL)
		if (*b == pressed)
			start_answer = pressed;
	pressed = start_answer;
	mutexUnlock(&start_lock);
	return pressed;
}

/* gxhost.h's: what the program that starts is doing, and how far it is. */
void gx_start_say(const char *text, long done)
{
	nx_start_screen_set(text, done, NULL);
}

/* What went wrong. Waits for A (1) or + (0). */
long gx_start_ask(const char *text, int again)
{
	char answer;

	nx_start_screen_set(text, OVERLAY_START_WAITS, again ? "A Try again\n+ Close" : "+ Close");
	while (!(answer = start_answer))
		svcSleepThread(20000000ULL);
	nx_start_screen_set(answer == 'A' ? "Starting" : "Closing", OVERLAY_START_WORKS, NULL);
	return answer == 'A';
}

/*
 * The console and whoever takes the screen from it. The console draws under
 * nx_screen_lock, and only under it: when libnx fails to get a buffer to draw in
 * (which happens, for a reason still unknown), the thread that draws stops
 * for good inside libnx, lock in hand, and nothing else may depend on it.
 */
void nx_console_off(void)
{
	int locked = 0;

	/* nx_display() draws all the time: it has to leave the lock alone first. */
	start_ends = 1;
	for (int i = 0; i < 100 && nx_console_on == SCREEN_START && start_ends == 1; i++)
		svcSleepThread(5000000ULL);
	for (int i = 0; i < 50 && !(locked = mutexTryLock(&nx_screen_lock)); i++)
		svcSleepThread(10000000ULL);
	if (!locked) {
		/* The thread that draws is stuck: take the window as it is. */
		nx_console_on = SCREEN_GIVEN;
		nwindowReleaseBuffers(nwindowGetDefault());
		return;
	}
	screen_close();
	mutexUnlock(&nx_screen_lock);
}

void nx_console_back(void)
{
	if (!mutexTryLock(&nx_screen_lock))
		return;
	if (!nx_console_on) {
		consoleInit(NULL);
		nx_console_on = SCREEN_LOG;
	}
	mutexUnlock(&nx_screen_lock);
}

/* The only thread that draws: consoleUpdate() is not thread-safe, and the
 * console may stop for good in there (see nx_console_off()). */
void nx_display(void *arg)
{
	for (;;) {
		int drawn;

		mutexLock(&nx_screen_lock);
		drawn = nx_console_on == SCREEN_START && start_ends < 2;
		if (drawn)
			start_screen_draw();
		else if (nx_console_on == SCREEN_LOG)
			consoleUpdate(NULL);
		mutexUnlock(&nx_screen_lock);
		if (nx_console_on == SCREEN_GIVEN)
			return;   /* for good: only the Switch gets it back (nx_console_back()) */
		if (!drawn)
			svcSleepThread(16666666ULL);
	}
}

/* The start screen until Linux starts: the button pressed. */
char nx_start_screen_ask(PadState *pad, const char *text, long done, const char *buttons)
{
	char pressed;

	nx_start_screen_set(text, done, buttons);
	while (appletMainLoop()) {
		padUpdate(pad);
		if ((pressed = nx_start_screen_pressed(pad)))
			return pressed;
		svcSleepThread(16666666ULL);
	}
	nx_leave();   /* the HOME menu closes us, and waits for the process to end */
}

void nx_say_and_wait(PadState *pad, const char *text)
{
	nx_start_screen_ask(pad, text, OVERLAY_START_WAITS, "+ Close");
}

NX_NORETURN void nx_close_program(void)
{
	nx_console_off();
	nx_hand_back();
	nx_leave();   /* not a return: see __libnx_initheap() */
}
