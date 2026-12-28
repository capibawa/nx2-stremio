/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * overlay - the start screen: a beam of light, and what the program is doing. See overlay.c.
 */
#ifndef GX_OVERLAY_H
#define GX_OVERLAY_H

#include <stdint.h>

/* Always this large, for the thread that draws it only. overlay_start_open(): -1: no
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

#endif
