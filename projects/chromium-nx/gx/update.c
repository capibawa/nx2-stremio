/*
 * update - new versions of this program from its releases on GitHub. After
 * chromium-nx's launcher/update.c.
 *
 * A release has the zip that people download, too: nx2-stremio-1.0.1.zip in
 * the release with the tag v1.0.1. GitHub sends releases/latest to the page of
 * the newest one, whose address ends in the tag. That is looked up while
 * Stremio runs, so that no start waits for the network. What was found is
 * offered at the next start, before Linux has the image open.
 *
 * The zip goes into <its name>.part, which a later try goes on from. The
 * program and the image are unpacked from it as <name>.new. They take their
 * places only once both are there and have the checksums that the zip has for
 * them, and what was there is kept as <name>.old. If the new version ends
 * before it is on the screen, the next start offers to go back.
 * stremio-data.ext4 is never touched here.
 *
 * curl does HTTPS with the console's own TLS (libnx).
 */
#include <switch.h>
#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#include <zlib.h>
#include "gx.h"
#include "update.h"
#include "version.h"

#ifndef UPDATE_DIR
#define UPDATE_DIR "sdmc:/switch/nx2-stremio"
#endif
/* A test build is given a server of its own. */
#ifndef UPDATE_RELEASES
#define UPDATE_RELEASES "https://github.com/" UPDATE_REPO "/releases/"
#endif
#ifndef UPDATE_WAIT
#define UPDATE_WAIT 15   /* seconds on the screen, for a version that works */
#endif
#define STATE UPDATE_DIR "/update.txt"
#define ZIP "nx2-stremio-"   /* <version>.zip */
#define WEEK (7 * 24 * 3600)

/* The image first, the program last: until the program is replaced, the old
 * one starts, and can undo it (update_begin()). */
enum { IMAGE, PROGRAM, FILES };
static const char *const names[FILES] = { UPDATE_IMAGE, UPDATE_PROGRAM };

/* What is kept from one start to the next (STATE). */
static struct {
	char found[16];         /* a newer version, or "" */
	long long later;        /* when it is offered; NEVER */
	char trial[16];         /* the version just installed, until it has worked */
	int started;            /* it has been started, or 2: and has opened the screen */
	char from[8], to[8];    /* a swap under way: see swap() */
} kept;
#define NEVER 0x7fffffffffffffffLL

static Mutex lock;
static struct update_status status;
static Thread worker;
static int worker_started, cancel_wanted;

/* ---------- what is kept ---------- */

static void load(void)
{
	char line[64];
	FILE *f = fopen(STATE, "r");

	memset(&kept, 0, sizeof(kept));
	/* A line is one of these. */
	while (f && fgets(line, sizeof(line), f))
		(void)(sscanf(line, "found=%15s", kept.found) == 1 || sscanf(line, "later=%lld", &kept.later) == 1 ||
		       sscanf(line, "trial=%15s", kept.trial) == 1 || sscanf(line, "started=%d", &kept.started) == 1 ||
		       sscanf(line, "from=%7s", kept.from) == 1 || sscanf(line, "to=%7s", kept.to) == 1);
	if (f)
		fclose(f);
}

/* Returns whether it is on the card. */
static int save(void)
{
	FILE *f = fopen(STATE, "w");
	int ok = f != NULL;

	if (f) {
		if (kept.found[0])
			fprintf(f, "found=%s\nlater=%lld\n", kept.found, kept.later);
		if (kept.trial[0])
			fprintf(f, "trial=%s\nstarted=%d\n", kept.trial, kept.started);
		if (kept.from[0])
			fprintf(f, "from=%s\nto=%s\n", kept.from, kept.to);
		ok = !fflush(f) && !fsync(fileno(f));
		ok = !fclose(f) && ok;
	}
	if (!ok)
		host_log("gx: update: " STATE " cannot be written: %s\n", strerror(errno));
	return ok;
}

/* ---------- the files on the card ---------- */

/* <name>, or <name>.<suffix>. */
static const char *path_of(int file, const char *suffix, char out[static 256])
{
	snprintf(out, 256, UPDATE_DIR "/%s%s%s", names[file], suffix[0] ? "." : "", suffix);
	return out;
}

static int there(int file, const char *suffix)
{
	char path[256];

	return !access(path_of(file, suffix, path), F_OK);
}

static int move(int file, const char *from, const char *to)
{
	char a[256], b[256];

	path_of(file, from, a);
	path_of(file, to, b);
	remove(b);   /* the card's file system replaces nothing */
	if (!rename(a, b))
		return 1;
	host_log("gx: update: %s cannot become %s: %s\n", a, b, strerror(errno));
	return 0;
}

/* The program has not been moved: the image goes back where it was too. If
 * this was on the way back to the old version, that is offered again. */
static void undo_swap(void)
{
	int back = !strcmp(kept.from, "old");

	if (!there(PROGRAM, kept.to) && there(IMAGE, kept.to)) {
		if (there(IMAGE, ""))
			move(IMAGE, "", kept.from);
		move(IMAGE, kept.to, "");
	}
	kept.from[0] = kept.to[0] = 0;
	snprintf(kept.trial, sizeof(kept.trial), "%s", back ? GX_VERSION : "");
	kept.started = back;
	save();
}

/* Both files' <name>.<from> take the places of <name>, which become
 * <name>.<to>. If the console is switched off meanwhile, update_begin() goes
 * on from what is kept. */
static int swap(const char *from, const char *to, const char *trial)
{
	char path[256];

	for (int i = 0; i < FILES; i++)
		remove(path_of(i, to, path));
	snprintf(kept.from, sizeof(kept.from), "%s", from);
	snprintf(kept.to, sizeof(kept.to), "%s", to);
	snprintf(kept.trial, sizeof(kept.trial), "%s", trial);
	kept.started = 0;
	if (!save()) {
		kept.from[0] = kept.trial[0] = 0;
		return 0;
	}
	if (!move(IMAGE, "", to) || !move(IMAGE, from, "") || !move(PROGRAM, "", to)) {
		undo_swap();
		return 0;
	}
	if (!move(PROGRAM, from, "")) {
		move(PROGRAM, to, "");
		undo_swap();
		return 0;
	}
	kept.from[0] = 0;
	save();
	return 1;
}

/* -1, 0 or 1, as a is older, the same or newer than b ("0.10.0" > "0.9.2"). */
static int version_compare(const char *a, const char *b)
{
	for (;;) {
		char *end_a, *end_b;
		long x = strtol(a, &end_a, 10), y = strtol(b, &end_b, 10);

		if (x != y)
			return x < y ? -1 : 1;
		if (*end_a != '.' && *end_b != '.')
			return 0;
		a = *end_a == '.' ? end_a + 1 : end_a;
		b = *end_b == '.' ? end_b + 1 : end_b;
	}
}

static int can_go_back(void)
{
	return !strcmp(kept.trial, GX_VERSION) && there(IMAGE, "old") && there(PROGRAM, "old");
}

int update_begin(char version[static 16])
{
	load();
	if (kept.from[0]) {
		host_log("gx: update: the last one was cut short\n");
		if (there(PROGRAM, kept.to))
			kept.from[0] = 0;   /* this is the new program */
		else
			undo_swap();
	}
	if (!strcmp(kept.trial, GX_VERSION)) {
		if (kept.started && can_go_back())
			return kept.started == 1 ? UPDATE_HAD_NO_SCREEN : UPDATE_DID_NOT_START;
		kept.started = 1;
		save();
	}
	if (version_compare(kept.found, GX_VERSION) <= 0 || time(NULL) < kept.later)
		return UPDATE_NOTHING;
	snprintf(version, 16, "%s", kept.found);
	return UPDATE_OFFERED;
}

void update_later(void)
{
	kept.later = time(NULL) + WEEK;
	save();
}

int update_go_back(void)
{
	char path[256];

	snprintf(kept.found, sizeof(kept.found), "%s", GX_VERSION);
	kept.later = NEVER;
	if (!swap("old", "failed", ""))
		return 0;
	for (int i = 0; i < FILES; i++)
		remove(path_of(i, "failed", path));
	return 1;
}

void update_has_screen(void)
{
	if (kept.trial[0] && kept.started == 1) {
		kept.started = 2;
		save();
	}
}

int update_has_no_screen(void)
{
	return can_go_back() && update_go_back();
}

/* ---------- the network ---------- */

/* curl's own time limits were seen not to end a connection to a host that
 * does not answer: they are kept here, by the console's clock, in curl's
 * progress callback (which is called every second or so whatever happens). */
#define PATIENCE 30000000000ULL   /* ns without a byte */

struct moving {
	uint64_t resumed;
	curl_off_t last;
	u64 since;   /* when the last byte came */
};

static int moves(void *arg, curl_off_t total, curl_off_t now, curl_off_t up_total, curl_off_t up_now)
{
	struct moving *m = arg;
	u64 tick = armGetSystemTick();

	(void)up_total, (void)up_now;
	if (status.state == UPDATE_DOWNLOADING && total) {
		mutexLock(&lock);
		status.total = m->resumed + (uint64_t)total;
		status.done = m->resumed + (uint64_t)now;
		mutexUnlock(&lock);
	}
	if (now != m->last) {
		m->last = now;
		m->since = tick;
	}
	return armTicksToNs(tick - m->since) > PATIENCE || __atomic_load_n(&cancel_wanted, __ATOMIC_SEQ_CST);
}

/* A request for the address, which is given up once nothing moves. */
static CURL *request(const char *url, struct moving *m)
{
	CURL *c = curl_easy_init();

	if (!c)
		return NULL;
	m->since = armGetSystemTick();
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "nx2-stremio/" GX_VERSION);
	curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);   /* also to where the repository has moved */
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 8L);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, moves);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, m);
	return c;
}

static CURLcode perform(CURL *c, const char *url)
{
	CURLcode rc = curl_easy_perform(c);
	long code = 0;

	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	if (code == 416)   /* nothing is left to download; the console's curl calls that an error */
		return CURLE_OK;
	if (rc != CURLE_OK)
		host_log("gx: update: %s: %s (HTTP %ld)\n", url, curl_easy_strerror(rc), code);
	return rc;
}

/* The newest release's version. Returns whether it is known. */
static int find_newest(char version[static 16])
{
	struct moving moving = { 0 };
	CURL *c = request(UPDATE_RELEASES "latest", &moving);
	const char *to = NULL, *tag;
	int found = 0;

	if (!c)
		return 0;
	curl_easy_setopt(c, CURLOPT_NOBODY, 1L);
	if (perform(c, UPDATE_RELEASES "latest") == CURLE_OK) {
		curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &to);
		tag = to ? strstr(to, "/releases/tag/v") : NULL;
		found = tag && sscanf(tag, "/releases/tag/v%15[0-9.]", version) == 1;
		if (!found)
			host_log("gx: update: no release at %s\n", to ? to : UPDATE_RELEASES "latest");
	}
	curl_easy_cleanup(c);
	return found;
}

/* ---------- installing ---------- */

#define CARD_FULL "The SD card is full\n\nThe update needs about 130 MB. Make some room and try again."

static void fail(const char *why)
{
	mutexLock(&lock);
	status.error = why;
	status.state = UPDATE_FAILED;
	mutexUnlock(&lock);
}

/* What other downloads left goes. */
static void forget_other_parts(const char *mine)
{
	DIR *dir = opendir(UPDATE_DIR);
	char path[512];

	for (struct dirent *d; dir && (d = readdir(dir));) {
		size_t n = strlen(d->d_name);

		if (strncmp(d->d_name, ZIP, sizeof(ZIP) - 1) || strcmp(d->d_name + n - 5, ".part"))
			continue;
		snprintf(path, sizeof(path), UPDATE_DIR "/%s", d->d_name);
		if (strcmp(path, mine))
			remove(path);
	}
	if (dir)
		closedir(dir);
}

/* The version's zip into part. */
static int download(const char *version, const char *part)
{
	struct moving moving = { 0 };
	char url[256];
	struct stat st;
	CURLcode rc;
	CURL *c;
	FILE *f;

	forget_other_parts(part);
	if (!stat(part, &st))
		moving.resumed = st.st_size;
	f = fopen(part, "ab");
	if (!f) {
		host_log("gx: update: %s: %s\n", part, strerror(errno));
		fail("The SD card cannot be written to\n\nThe file log.txt in /switch/nx2-stremio says why.");
		return 0;
	}
	setvbuf(f, NULL, _IOFBF, 1 << 20);
	snprintf(url, sizeof(url), UPDATE_RELEASES "download/v%s/" ZIP "%s.zip", version, version);
	c = request(url, &moving);
	if (c) {
		curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
		curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)moving.resumed);
	}
	rc = c ? perform(c, url) : CURLE_OUT_OF_MEMORY;
	curl_easy_cleanup(c);
	if (fclose(f) && rc == CURLE_OK)
		rc = CURLE_WRITE_ERROR;
	if (rc == CURLE_WRITE_ERROR)
		fail(CARD_FULL);
	else if (rc != CURLE_OK)
		fail("The download stopped\n\nCheck the console's internet connection. The update goes on from where it stopped.");
	return rc == CURLE_OK;
}

/* packed bytes of the zip, from where it is read, into out. Returns
 * Z_STREAM_END, Z_ERRNO if the card did not take it all, or what is wrong. */
static int unpack_file(FILE *zip, uint32_t packed, int method, uint32_t checksum, FILE *out)
{
	enum { PIECE = 1 << 20 };
	unsigned char *in = malloc(PIECE), *piece = malloc(PIECE);
	z_stream z = { 0 };
	uint32_t sum = 0;
	int state = in && piece ? inflateInit2(&z, -MAX_WBITS) : Z_MEM_ERROR;

	while (state == Z_OK) {
		size_t n;

		if (!z.avail_in) {
			z.next_in = in;
			z.avail_in = fread(in, 1, packed < PIECE ? packed : PIECE, zip);
			packed -= z.avail_in;
		}
		if (method == Z_DEFLATED) {
			z.next_out = piece;
			z.avail_out = PIECE;
			state = inflate(&z, Z_NO_FLUSH);
			n = PIECE - z.avail_out;
		} else {   /* as it is: zip does that if packing gains nothing */
			memcpy(piece, in, n = z.avail_in);
			z.avail_in = 0;
			state = !packed ? Z_STREAM_END : n ? Z_OK : Z_BUF_ERROR;
		}
		sum = crc32(sum, piece, n);
		if (state == Z_STREAM_END && sum != checksum)
			state = Z_DATA_ERROR;
		if (fwrite(piece, 1, n, out) != n)
			state = Z_ERRNO;
	}
	inflateEnd(&z);
	free(in);
	free(piece);
	return state;
}

/* The image and the program out of the release's zip, each as <name>.new. In
 * front of each file in a zip is a header with its size, checksum and name. */
static int unpack(const char *part)
{
	static const char folder[] = "switch/nx2-stremio/";
	unsigned char head[30];
	char name[256], path[256];
	int missing = FILES, state = Z_OK;
	FILE *zip = fopen(part, "rb");

	while (missing && zip && fread(head, 1, sizeof(head), zip) == sizeof(head) && !memcmp(head, "PK\3\4", 4)) {
		uint16_t method, name_len, more_len;
		uint32_t checksum, packed;
		long data;

		memcpy(&method, head + 8, 2);
		memcpy(&checksum, head + 14, 4);
		memcpy(&packed, head + 18, 4);
		memcpy(&name_len, head + 26, 2);
		memcpy(&more_len, head + 28, 2);
		if (name_len >= sizeof(name) || fread(name, 1, name_len, zip) != name_len)
			break;
		name[name_len] = 0;
		data = ftell(zip) + more_len;
		fseek(zip, data, SEEK_SET);
		for (int i = 0; i < FILES; i++) {
			FILE *out;

			if (strncmp(name, folder, sizeof(folder) - 1) || strcmp(name + sizeof(folder) - 1, names[i]))
				continue;
			out = fopen(path_of(i, "new", path), "wb");
			state = out ? unpack_file(zip, packed, method, checksum, out) : Z_ERRNO;
			if (out && fclose(out) && state == Z_STREAM_END)
				state = Z_ERRNO;
			if (state == Z_STREAM_END)
				missing--;
		}
		if (state != Z_OK && state != Z_STREAM_END)
			break;
		fseek(zip, data + packed, SEEK_SET);
	}
	if (zip)
		fclose(zip);
	if (!missing)
		return 1;
	host_log("gx: update: %s: %d files cannot be unpacked: %d, %s\n", part, missing, state, strerror(errno));
	for (int i = 0; i < FILES; i++)
		remove(path_of(i, "new", path));
	if (state == Z_ERRNO) {
		fail(CARD_FULL);
	} else {
		remove(part);
		fail("The download was damaged on its way\n\nTry again.");
	}
	return 0;
}

static void install(void *unused)
{
	char newest[16], part[256];

	(void)unused;
	if (!find_newest(newest)) {
		fail("No connection to the update's server\n\nCheck the console's internet connection, then try again.");
		return;
	}
	if (version_compare(newest, GX_VERSION) <= 0) {
		kept.found[0] = 0;
		save();
		fail("The update was withdrawn\n\nYou have the newest version.");
		return;
	}
	mutexLock(&lock);
	status.state = UPDATE_DOWNLOADING;
	mutexUnlock(&lock);
	snprintf(part, sizeof(part), UPDATE_DIR "/" ZIP "%s.zip.part", newest);
	if (!download(newest, part) || !unpack(part))
		return;
	if (!swap("new", "old", newest)) {
		fail("The update cannot be installed\n\nNothing has changed. The file log.txt in /switch/nx2-stremio says why.");
		return;
	}
	remove(part);
	host_log("gx: update: %s is installed\n", newest);
	mutexLock(&lock);
	status.state = UPDATE_INSTALLED;
	mutexUnlock(&lock);
}

static void run_install(void *unused)
{
	if (R_FAILED(socketInitializeDefault())) {
		host_log("gx: update: no sockets\n");
		fail("No connection to the update's server\n\nCheck the console's internet connection, then try again.");
		return;
	}
	curl_global_init(CURL_GLOBAL_DEFAULT);
	appletSetAutoSleepDisabled(true);
	install(unused);
	appletSetAutoSleepDisabled(false);
	curl_global_cleanup();
	socketExit();   /* Linux's network has its own settings (host_net_init()) */
}

static int start(void (*fn)(void *))
{
	__atomic_store_n(&cancel_wanted, 0, __ATOMIC_SEQ_CST);
	worker_started = R_SUCCEEDED(threadCreate(&worker, fn, NULL, NULL, 0x40000, 0x2C, -2)) &&
			 R_SUCCEEDED(threadStart(&worker));
	if (!worker_started)
		host_log("gx: update: no thread\n");
	return worker_started;
}

void update_cancel(void)
{
	__atomic_store_n(&cancel_wanted, 1, __ATOMIC_SEQ_CST);
	if (worker_started) {
		threadWaitForExit(&worker);
		threadClose(&worker);
		worker_started = 0;
	}
}

void update_install(void)
{
	update_cancel();   /* the last try's thread, which has ended */
	memset(&status, 0, sizeof(status));
	if (!start(run_install))
		fail("The update cannot be installed\n\nThe file log.txt in /switch/nx2-stremio says why.");
}

void update_status(struct update_status *out)
{
	mutexLock(&lock);
	*out = status;
	mutexUnlock(&lock);
}

/* ---------- while Stremio runs ---------- */

static void watch(void *unused)
{
	char newest[16];

	(void)unused;
	svcSleepThread(UPDATE_WAIT * 1000000000ULL);
	if (kept.trial[0]) {
		host_log("gx: update: %s works\n", kept.trial);
		kept.trial[0] = 0;
		save();
	}
	/* The sockets are Linux's network's. */
	curl_global_init(CURL_GLOBAL_DEFAULT);
	if (find_newest(newest) && strcmp(newest, kept.found)) {
		host_log("gx: update: the newest version is %s\n", newest);
		if (version_compare(newest, GX_VERSION) > 0) {
			snprintf(kept.found, sizeof(kept.found), "%s", newest);
			kept.later = 0;
			save();
		}
	}
	curl_global_cleanup();
}

void update_watch(void)
{
	start(watch);
}
