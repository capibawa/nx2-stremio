/* Changed in December 2026 to run Stremio on the Switch 2. */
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
#include "draw.h"
#include "splash.h"

/* What of ours is on the screen; changed under nx_screen_lock. The start screen
 * is for a program with a window (-w), which takes its place; the log is then
 * in its file only. */
volatile int nx_console_on;
Mutex nx_screen_lock;

/* What the start screen says: the guest sets it (gx_start_say(),
 * gx_start_ask()), start_screen() draws it, the main thread answers. */
#define START_COMES_NS 350000000ULL
#define START_FADES_NS 150000000ULL
static Mutex start_lock;
static char start_text[400] = "Starting";
static long start_done = SPLASH_WORKS;
static const char *start_buttons;   /* a line "A Try again" each; NULL: nothing is asked */
static volatile char start_answer;   /* the button pressed, or 0 */
static u32 *start_picture;
static volatile int start_opened;   /* or -1: it cannot be */
static volatile int start_ends;   /* 1: it is to fade out; 2: it has */

static void start_screen_draw(void)
{
	static char drawn_text[sizeof(start_text)];
	static const char *drawn_buttons;
	static int drawn_brightness;
	static u64 clock, opened_at, ends_at, work, most;
	static unsigned count;
	const u64 frame = 1000000000 / 60;
	char text[sizeof(start_text)];
	const char *buttons;
	int brightness, whole = 0;
	long done;
	s64 late;
	u64 began;

	mutexLock(&start_lock);
	strcpy(text, start_text);
	done = start_done;
	buttons = start_buttons;
	mutexUnlock(&start_lock);
	if (buttons != drawn_buttons || strcmp(text, drawn_text)) {
		splash_say(text, buttons);
		strcpy(drawn_text, text);
		drawn_buttons = buttons;
		whole = 1;
	}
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
		whole = 1;
	drawn_brightness = brightness;

	splash_draw(start_picture, SPLASH_WIDTH, (clock - opened_at) / 1e9f, done, brightness, whole);
	began = host_now_ns() - began;
	began += nx_screen_show_start(start_picture, SPLASH_WIDTH, SPLASH_HEIGHT);
	work += began;
	count++;
	if (began > most)
		most = began;
	if (ends_at && !brightness) {
		host_log("gx: start screen: %u pictures, %.1f ms of work for one, %.1f at most\n", count, work / count / 1e6, most / 1e6);
		start_ends = 2;
	}
}

static void screen_close(void)
{
	if (nx_console_on == SCREEN_LOG) {
		consoleExit(NULL);
	} else if (nx_console_on == SCREEN_START) {
		draw_start_end();
		free(start_picture);
		splash_close();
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

	nx_start_screen_set(text, SPLASH_WAITS, again ? "A Try again\n+ Close" : "+ Close");
	while (!(answer = start_answer))
		svcSleepThread(20000000ULL);
	nx_start_screen_set(answer == 'A' ? "Starting" : "Closing", SPLASH_WORKS, NULL);
	return answer == 'A';
}

/* For whoever takes the screen from the console or the start screen, whose
 * thread draws under nx_screen_lock, and only under it. -1 if it does not come
 * out of there: then there is no picture at all, so it gets plenty of time. */
int nx_console_off(void)
{
	int locked = 0;

	/* start_screen() draws all the time: it has to leave the lock alone first. */
	start_ends = 1;
	for (int i = 0; i < 1000 && nx_console_on == SCREEN_START && start_ends == 1; i++)
		svcSleepThread(5000000ULL);
	for (int i = 0; i < 1000 && !(locked = mutexTryLock(&nx_screen_lock)); i++)
		svcSleepThread(10000000ULL);
	if (!locked) {
		nx_console_on = SCREEN_GIVEN;
		host_log("gx: the thread that draws the start screen is stuck\n");
		return -1;
	}
	screen_close();
	mutexUnlock(&nx_screen_lock);
	return 0;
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

/* The start screen's thread, which opens the screen too: the graphics driver
 * needs a larger stack than the main thread may have. */
static void start_screen(void *arg)
{
	int opened;

	(void)arg;
	svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2C);
	start_picture = malloc(SPLASH_WIDTH * SPLASH_HEIGHT * sizeof(u32));
	opened = start_picture && !splash_open() && !nx_screen_open();
	if (opened)
		nx_console_on = SCREEN_START;
	start_opened = opened ? 1 : -1;
	while (nx_console_on == SCREEN_START) {
		int drawn;

		mutexLock(&nx_screen_lock);
		drawn = nx_console_on == SCREEN_START && start_ends < 2;
		if (drawn)
			start_screen_draw();
		mutexUnlock(&nx_screen_lock);
		if (!drawn)
			svcSleepThread(5000000ULL);
	}
	host_thread_exit();
}

/* In the place of the console. */
int nx_start_screen_open(void)
{
	mutexLock(&nx_screen_lock);
	screen_close();
	mutexUnlock(&nx_screen_lock);
	if (host_thread_start(start_screen, NULL))
		return -1;
	while (!start_opened)
		svcSleepThread(1000000ULL);
	return start_opened > 0 ? 0 : -1;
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
	nx_start_screen_ask(pad, text, SPLASH_WAITS, "+ Close");
}

NX_NORETURN void nx_close_program(void)
{
	nx_console_off();
	nx_hand_back();
	nx_leave();   /* not a return: see __libnx_initheap() */
}
