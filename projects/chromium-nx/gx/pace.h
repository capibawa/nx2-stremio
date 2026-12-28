/*
 * pace - when the pictures of a video are shown. See pace.c.
 *
 * All times are host_now_ns()'s.
 */
#ifndef GX_PACE_H
#define GX_PACE_H

#include <stdint.h>

/* From the host, where it can tell: how many pictures a second the screen
 * takes (0: not known), and whether it takes one whenever there is one. */
void pace_screen(int hz, int variable);
/* A picture of a video is about to be given to the screen, for the first time or
 * once more; and when it should be given again if no other one is
 * (UINT64_MAX: it need not be). */
void pace_taken(int first_time);
uint64_t pace_again(void);
/* Whether a picture of the window is better shown with the video's that is due
 * then. */
int pace_together(uint64_t due);
/* A picture was given to the screen, and later, once for each: when it came on
 * the screen (0: it is not known). */
void pace_given(void);
void pace_shown(uint64_t given, uint64_t at);
/* Whether one was given and is not on the screen yet. */
int pace_in_flight(void);

/* A picture of a video came from the guest at `now`: when to give it to the
 * screen. For each of them, in their order. */
uint64_t pace_picture(uint64_t now);

#endif
