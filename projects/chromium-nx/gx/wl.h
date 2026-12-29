/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * wl - the display Stremio draws on: a Wayland compositor small enough to live
 * in the host. See wl.c.
 */
#ifndef GX_WL_H
#define GX_WL_H

#include <stddef.h>
#include <stdint.h>

/* GX_1080P (a build of its own): for a client that draws with the processor
 * and knows no scales. */
#ifdef GX_1080P
#define WL_SCREEN_WIDTH 1920
#define WL_SCREEN_HEIGHT 1080
#else
#define WL_SCREEN_WIDTH 1280
#define WL_SCREEN_HEIGHT 720
#endif
/* Fingers on the touch screen told apart (struct input's finger). */
#define WL_FINGERS 5

/* Opens the display (the socket /run/wayland-0 of the guest) and starts the
 * thread that serves it. To be called once the kernel runs and its /run is
 * there, before the guest starts; the guest finds the display with
 * XDG_RUNTIME_DIR=/run and WAYLAND_DISPLAY=wayland-0. */
int wl_start(void);

/* Asks the window to close, the way its user would, so that the program
 * behind it ends as it means to; wl_closed() says when it is gone. If it does
 * not go, host_exit() is called after a few seconds all the same. */
void wl_close(void);
int wl_closed(void);

/* What the host provides, called from the one thread of wl.c, together with
 * host_input() of input.h for what the user does. */

/* The user wants to type: text holds what the field has now, and gets what it
 * should have instead. Returns 0 if the user gave up. May take as long as
 * the user does. */
int host_ask_text(char *text, size_t room);

/* The same for a program that asks for it itself (GX_SYS_ASK_TEXT): waits for
 * the answer. Any thread but the one of wl.c. */
int wl_ask_text(char *text, size_t room);

/* The window's picture: rows of stride bytes, four per pixel in the order
 * blue, green, red, opacity. Valid until the call returns. NULL if it is still
 * the last one. Behind it, where it is not opaque, the video there is, or
 * black (NULL). Only the rows from top to before bottom differ from the last
 * one, if that was as large. If not `now` they are only taken, for the next
 * call to show. The time copying them took, in nanoseconds. */
struct picture;
uint64_t host_present(const uint8_t *pixels, int width, int height, int stride, int top, int bottom,
		      const struct picture *video, int now);

/* The same with the picture that draw.h's draw_layers() put together. */
uint64_t host_present_drawn(int width, int height, const struct picture *video, int now);

/* Whether the screen has had another size since the last picture (the dock):
 * what is on it is then to be shown again. */
int host_screen_changed(void);

#endif
