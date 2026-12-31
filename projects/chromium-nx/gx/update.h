/*
 * update - new versions of this program from its releases on GitHub. See
 * update.c.
 */
#ifndef GX_UPDATE_H
#define GX_UPDATE_H

#include <stdint.h>

#define UPDATE_REPO "capibawa/nx2-stremio"
#define UPDATE_PROGRAM "nx2-stremio.nro"
#define UPDATE_IMAGE "nx2-stremio.img"

/* Before anything of UPDATE_IMAGE is opened: puts right an installation that
 * was cut short. Returns what there is to ask. */
enum {
	UPDATE_NOTHING,
	UPDATE_OFFERED,         /* version can be installed */
	UPDATE_DID_NOT_START,   /* this version is new, and ended before Stremio was on the screen */
	UPDATE_HAD_NO_SCREEN,   /* ... and before it had opened the screen */
};
int update_begin(char version[static 16]);

/* The screen is open, or cannot be: then a version that is new gives way to the
 * one before, and does not offer itself again. Returns whether it did. */
void update_has_screen(void);
int update_has_no_screen(void);

/* "Not now": the version is offered again in a week. */
void update_later(void);

/* Downloads the newest release and puts it in place, on a thread of its own. */
void update_install(void);
enum {
	UPDATE_CONNECTING,
	UPDATE_DOWNLOADING,
	UPDATE_INSTALLED,   /* to be started again */
	UPDATE_FAILED,
};
struct update_status {
	int state;
	uint64_t done, total;   /* bytes; total is 0 until it is known */
	const char *error;      /* UPDATE_FAILED: for the start screen */
};
void update_status(struct update_status *out);
/* Stops update_install(), and waits for its end. What was downloaded is kept
 * for the next time. */
void update_cancel(void);

/* The version before takes its place again; it does not offer this one.
 * Returns whether that worked. */
int update_go_back(void);

/* The program is on the screen: if it still is in a while, this version
 * works, and it is time to look for a newer one, to be offered at the next
 * start. On a thread of its own. */
void update_watch(void);

#endif
