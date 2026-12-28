/* check.c - before the app starts: updates, and whether what it needs is there. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>
#include "nx.h"
#include "overlay.h"
#include "update.h"
#include "version.h"

/* Another version of the program is on the card now: the homebrew menu's
 * loader starts it once this one has ended. */
static NX_NORETURN void start_again(PadState *pad, const char *done)
{
	static const char program[] = GX_DIR "/" UPDATE_PROGRAM;
	char text[128];
	Result rc = envSetNextLoad(program, program);

	if (R_FAILED(rc)) {
		host_log("gx: update: the loader cannot start %s (%#x)\n", program, rc);
		snprintf(text, sizeof(text), "%s\n\nClose Stremio and start it again.", done);
		nx_say_and_wait(pad, text);
	}
	nx_close_program();
}

/* Shows how far the update is. Returns whether it is installed; if not and
 * why is not NULL afterwards, it failed, or else B was pressed. */
static int install_update(PadState *pad, const char **why)
{
	struct update_status s;
	char text[64];

	update_install();
	nx_start_screen_set("Connecting", OVERLAY_START_WORKS, "B Stop");
	for (;;) {
		update_status(&s);
		if (s.state >= UPDATE_INSTALLED)
			break;
		if (s.state == UPDATE_DOWNLOADING && s.total) {
			snprintf(text, sizeof(text), "Downloading the update\n\n%lu of %lu MB", (unsigned long)(s.done >> 20),
				 (unsigned long)(s.total >> 20));
			mutexLock(&nx_start_lock);
			strcpy(nx_start_text, text);
			nx_start_done = s.done * 100 / s.total;
			mutexUnlock(&nx_start_lock);
		}
		padUpdate(pad);
		if (!appletMainLoop()) {   /* as in nx_start_screen_ask() */
			update_cancel();
			nx_leave();
		}
		if (nx_start_screen_pressed(pad)) {
			update_cancel();
			update_status(&s);
			*why = NULL;
			return s.state == UPDATE_INSTALLED;
		}
		svcSleepThread(16666666ULL);
	}
	update_cancel();   /* its thread has ended */
	*why = s.error;
	return s.state == UPDATE_INSTALLED;
}

/* What there is to say about updates before Linux starts, whose image one
 * replaces. */
void nx_ask_about_updates(PadState *pad)
{
	char version[16], text[400];
	const char *why;
	int installed;

	switch (update_begin(version)) {
	case UPDATE_DID_NOT_START:
		if (nx_start_screen_ask(pad, "Stremio closed soon after the update\n\nTry version " GX_VERSION
				     " again, or go back to the version you had before.",
				     OVERLAY_START_WAITS, "A Try again\nB Go back") != 'B')
			break;
		if (update_go_back())
			start_again(pad, "The version before is back");
		nx_say_and_wait(pad, "The version before cannot be put back\n\nThe file log.txt in /switch/nx2-stremio says why.");
		nx_close_program();
	case UPDATE_OFFERED:
		snprintf(text, sizeof(text), "Version %s is available\n\nYou have " GX_VERSION
			 ". The update takes a minute or two, and you stay signed in.", version);
		if (nx_start_screen_ask(pad, text, OVERLAY_START_WAITS, "A Update\nB Not now") != 'A') {
			update_later();
			break;
		}
		while (!(installed = install_update(pad, &why)) && why &&
		       nx_start_screen_ask(pad, why, OVERLAY_START_WAITS, "A Try again\nB Not now") == 'A')
			;
		if (!installed)
			break;
		start_again(pad, "The update is installed");
	}
	nx_start_screen_set("Starting", OVERLAY_START_WORKS, NULL);
}

/* Linux and the programs on it are spread over more addresses than a process
 * of 36 bits (64 GB) has. The homebrew menu, and what is started from it, has
 * as many as the game it was opened with: 39 bits (512 GB) from a Switch 2
 * game. Says so and waits for + if these are too few; returns whether they
 * are enough. */
int nx_enough_addresses(PadState *pad)
{
	u64 size = 0;

	svcGetInfo(&size, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0);
	if (size >= (256ULL << 30))
		return 1;
	nx_say_and_wait(pad, "Stremio cannot run from here\n\nHold R while you open a Switch 2 game, then start Stremio from the "
		     "homebrew menu.");
	return 0;
}

/* A file that Stremio needs next to the program. */
int nx_is_there(const char *name, PadState *pad)
{
	char path[512], text[400];
	struct stat st;

	snprintf(path, sizeof(path), GX_DIR "/%s", name);
	if (!stat(path, &st))
		return 1;
	host_log("gx: %s: %s\n", path, strerror(errno));
	snprintf(text, sizeof(text), "A file is missing on the SD card\n\n"
		 "Copy it from the download to\n/switch/nx2-stremio/%s", name);
	nx_say_and_wait(pad, text);
	return 0;
}

extern const unsigned char empty_disk[], empty_disk_end[];   /* data.S */

/* The app's data, NAME next to the program: an empty disk at the first start,
 * which is in place only once it is whole. It is not in the download, where a
 * copy of the folder for an update would take the place of the one in use. */
int nx_have_data(const char *name, PadState *pad)
{
	char path[512], new[520];
	struct stat st;
	z_stream z = { .next_in = (Bytef *)empty_disk, .avail_in = empty_disk_end - empty_disk };
	size_t size = 1 << 20;
	unsigned char *piece;
	int state, written = 1;
	FILE *f;

	snprintf(path, sizeof(path), GX_DIR "/%s", name);
	if (!stat(path, &st))
		return 1;
	host_log("gx: %s is made\n", path);
	snprintf(new, sizeof(new), "%s.new", path);
	piece = malloc(size);
	f = fopen(new, "wb");
	state = piece && f ? inflateInit2(&z, MAX_WBITS + 16) : Z_MEM_ERROR;   /* a gzip file */
	while (state == Z_OK && written) {
		z.next_out = piece;
		z.avail_out = size;
		state = inflate(&z, Z_NO_FLUSH);
		written = fwrite(piece, 1, size - z.avail_out, f) == size - z.avail_out;
	}
	inflateEnd(&z);
	free(piece);
	if (f && fclose(f))
		written = 0;
	if (state == Z_STREAM_END && written && !rename(new, path))
		return 1;
	host_log("gx: %s: %d, %s\n", new, state, strerror(errno));
	remove(new);
	nx_say_and_wait(pad, "The SD card cannot be written to\n\nStremio keeps its data there. It needs 400 MB of free space.");
	return 0;
}
