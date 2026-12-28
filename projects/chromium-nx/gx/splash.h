/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * splash - the start screen: a beam of light, and what the program is doing. See splash.c.
 */
#ifndef GX_SPLASH_H
#define GX_SPLASH_H

#include <stdint.h>

/* Always this large, for the thread that draws it only. splash_open(): -1: no
 * memory. */
enum { SPLASH_WIDTH = 1920, SPLASH_HEIGHT = 1080 };
int splash_open(void);
void splash_close(void);
/* what: what is being done or went wrong, and after an empty line more about
 * it. buttons: "A Try again\n+ Close", or NULL. Before the first picture, and
 * whenever they change. */
void splash_say(const char *what, const char *buttons);
/* The next picture, seconds after the first one. done: how much, 0 to 100, or one
 * of these. brightness: 0 to 256. Not whole: only what moves has to be drawn, in
 * row y that is left of splash_moves(y). */
enum { SPLASH_WORKS = -1, SPLASH_WAITS = -2 };
void splash_draw(uint32_t *picture, int stride, float seconds, long done, int brightness, int whole);
int splash_moves(int y);

#endif
