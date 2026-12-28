/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * input - what the user does, from the host (nx/input.c, host_posix.c) to the window (wl.c).
 */
#ifndef GX_INPUT_H
#define GX_INPUT_H

enum {
	INPUT_NONE,
	INPUT_TOUCH_DOWN,   /* x, y: a finger on the window */
	INPUT_TOUCH_MOVE,
	INPUT_TOUCH_UP,
	INPUT_KEY,          /* x: a key pressed and let go, by the number Linux gives it */
	INPUT_KEY_DOWN,     /* x: a key held */
	INPUT_KEY_UP,       /* x: a key let go */
	INPUT_BUTTON,       /* x: a mouse button (Linux's BTN_*), y: 1 pressed, 0 let go */
	INPUT_MOTION,       /* x, y: how far the mouse moves, in pixels */
	INPUT_SCROLL,       /* x, y: pixels, right and down if positive */
	INPUT_QUIT,
};

struct input {
	int type;
	int x, y;
	int finger;         /* INPUT_TOUCH_*: which one, 0 to WL_FINGERS - 1 */
};

/* The next thing the user did: 0 if there is nothing. Called from the one thread of wl.c. */
int host_input(struct input *in);

#endif
