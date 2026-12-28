/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * overlay - the panel + opens over the browser: full screen, the way the
 * pad is used, the keyboard, quitting. See overlay.c.
 */
#ifndef GX_OVERLAY_H
#define GX_OVERLAY_H

#include <stdint.h>

/* What the user chose. */
enum {
	OVERLAY_NONE,
	OVERLAY_CLOSE,         /* the panel goes away, nothing else */
	OVERLAY_FULL_SCREEN,   /* full screen on or off */
	OVERLAY_ORIENTATION,   /* landscape or portrait, the other way */
	OVERLAY_KEYBOARD,      /* text to type into the page */
	OVERLAY_COPY,          /* what is selected, to the clipboard (Ctrl+C) */
	OVERLAY_PASTE,         /* the clipboard, where the text cursor is (Ctrl+V) */
	OVERLAY_QUIT,
	OVERLAY_LAUNCHER,      /* quit, and the launcher again */
	OVERLAY_PICKED,       /* a file was chosen in the file picker: overlay_picked() */
};

/* The file picker, for a page that asks for a file: the SD card's folders
 * and files. Open, overlay_is_open() is 1 and overlay_pad() and
 * overlay_touch() are its; the file chosen is a path of the card
 * ("sdmc:/..."). */
void overlay_picker_open(void);
const char *overlay_picked(void);

/* Called from the thread that reads the pad. full_screen: whether the window
 * fills the screen now. */
void overlay_open(int full_screen);
void overlay_close(void);
int overlay_is_open(void);
/* Buttons just pressed (libnx's HidNpadButton_*), or a finger put down at
 * (x, y): what they chose. */
int overlay_pad(uint64_t down);
int overlay_touch(int x, int y);
/* The window filled the screen or stopped: drawn again if it changed. */
void overlay_full_screen(int full_screen);
/* What the pad is for the page, chosen in the panel. */
enum {
	OVERLAY_BROWSER,      /* touch, and the pad to move between links */
	OVERLAY_KEYBOARD_MOUSE, /* a keyboard and a mouse, by the bindings */
	OVERLAY_CONTROLLER,   /* a game controller (the Gamepad API) */
};
int overlay_mode(void);
void overlay_set_mode(int mode);
/* The keyboard and mouse mode's bindings, to show them: a key per input of
 * keys.h (GX_INPUTS of them). */
void overlay_bindings(const int *keys);

/* The mouse pointer's picture (an arrow, its tip at the top left corner). */
const uint32_t *overlay_cursor(int *width, int *height);

/* The start screen: a beam of light, and what the program is doing. Always this
 * large, for the thread that draws it only. overlay_start_open(): -1: no
 * memory. */
enum { OVERLAY_START_WIDTH = 1920, OVERLAY_START_HEIGHT = 1080 };
int overlay_start_open(void);
void overlay_start_close(void);
/* what: what is being done or went wrong, and after an empty line more about
 * it. buttons: "A Try again\n+ Close", or NULL. Before the first picture, and
 * whenever they change. */
void overlay_start_say(const char *what, const char *buttons);
/* The next picture, seconds after the first one. done: how much, 0 to 100, or one
 * of these. brightness: 0 to 256. Not whole: only what moves has to be drawn, in
 * row y that is left of overlay_start_moves(y). */
enum { OVERLAY_START_WORKS = -1, OVERLAY_START_WAITS = -2 };
void overlay_start_draw(uint32_t *picture, int stride, float seconds, long done, int brightness, int whole);
int overlay_start_moves(int y);

/* For glwin.c (struct glwin_host): the picture, while the panel is open. */
const uint32_t *overlay_picture(int *x, int *y, int *width, int *height, unsigned *serial);

#endif
