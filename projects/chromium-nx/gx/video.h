/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * video - videos decoded by the host, for a guest that would do it itself.
 * See video.c for the host's side and guest/video.c for the guest's.
 */
#ifndef GX_VIDEO_H
#define GX_VIDEO_H

#include "gxhost.h"

/* The host's functions for the guest, by name ("gx_video_..."): NULL if the
 * name is not one of them. For host_symbol(). */
void *video_symbol(const char *name);

/* Says in the log how many pictures were decoded since it was last asked, and
 * how long each took: nothing if there were none. */
void video_report(void);
/* When the processor last had a picture larger than 1080p to decode
 * (host_now_ns()), 0: never. */
uint64_t video_large_at(void);

#endif
