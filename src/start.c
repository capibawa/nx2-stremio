/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * stremio-start PROGRAM APK ...: runs PROGRAM with its arguments. Before that, the first time and after a new version of ours, what
 * the image leaves out because it is Stremio's: fetches the app from Stremio's server, unpacks it and has dex2oat compile it.
 *
 * All of it is in HOME_DIR on the data disk. Each step ends with a file that says what it was done for, so that a step that was cut
 * off is done again:
 *   app                 the app that is unpacked there, as APP in the image names the one wanted: address, size and SHA-256
 *   oat/arm64/layer     the layer that the app was compiled for, as LAYER in the image
 *
 * What the user has in Stremio is in DATA. A newer Stremio may change it so that an older one cannot read it, so OLD_DATA keeps it as
 * the version before left it, with that version's "app", and gives it back if that version returns (gx/update.c).
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>
#include <zlib.h>
#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/sha256.h>
#include "gxhost.h"

#define HOME_DIR "/root/stremio"
#define APK HOME_DIR "/stremio-tv.apk"
#define FONT "assets/droid-sans-fallback.ttf"          /* the image's fonts have a link to it in HOME_DIR */
#define DATA "/root/d"
#define OLD_DATA "/root/before"
#define CACHE "/root/.cache/com.stremio.one"           /* the app's (Context.java): nothing in it is missed */
#define VERSION "/usr/share/stremio/version"
#define APP "/usr/share/stremio/app"
#define LAYER "/usr/share/stremio/layer"
#define COMPILER "/usr/share/stremio/compiler"         /* dex2oat's command line, an argument a line */
#define FROM_CARD "/root/SD/switch/nx2-stremio/stremio.apk"
#define PIECE (256 << 10)

/* What can go wrong, in the user's words: what, and after an empty line what to do. The log has the details. */
struct problem {
	int again;   /* it may be gone at the next try */
	const char *text;
};
static const struct problem
	OFFLINE = { 1, "No connection to Stremio's server\n\nCheck the console's internet connection, then try again." },
	STOPPED = { 1, "The download stopped\n\nCheck the console's internet connection, then try again." },
	NOT_PROVEN = { 1, "The connection to Stremio's server is not secure\n\nCheck that the console's date and time are right, then try again." },
	SERVER = { 1, "Stremio's server has a problem\n\nTry again later." },
	GONE = { 0, "This version of Stremio is no longer on its server\n\nInstall a newer release of this port. If you have the app's APK "
		    "file, save it on the SD card as\n/switch/nx2-stremio/stremio.apk" },
	OTHER_APP = { 1, "The download is not the right version of Stremio\n\nTry again. If this comes back, install a newer release of this port." },
	OTHER_ON_CARD = { 0, "stremio.apk on the SD card is not the right version\n\nDelete it, and Stremio is downloaded. Or put the right one "
			     "there: the readme says which." },
	CARD_FULL = { 0, "The SD card is too full\n\nStremio needs 400 MB. Make some room, then start it again." },
	MIXED = { 0, "The files on the SD card are not from the same release\n\nCopy nx2-stremio.nro and nx2-stremio.img from the same "
		     "download to\n/switch/nx2-stremio" },
	OURS = { 1, "Stremio could not be prepared\n\nThe file log.txt in /switch/nx2-stremio says why." };
static const struct problem *problem;   /* the last one */

/* Notes what went wrong, for the screen, and for the log what exactly; always -1. */
static __attribute__((format(printf, 2, 3))) int bad(const struct problem *what, const char *format, ...)
{
	va_list args;

	problem = what;
	fputs("stremio-start: ", stderr);
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
	return -1;
}

/* ---------- files ---------- */

/* The contents of a short file, or "" if there is none. */
static char *contents(const char *path, char *text, size_t room)
{
	int fd = open(path, O_RDONLY);
	ssize_t n = fd < 0 ? 0 : read(fd, text, room - 1);

	if (fd >= 0)
		close(fd);
	text[n < 0 ? 0 : n] = 0;
	return text;
}

static int same(const char *a, const char *b)
{
	char one[1024], other[1024];

	return *contents(a, one, sizeof(one)) && !strcmp(one, contents(b, other, sizeof(other)));
}

static int write_all(int fd, const void *data, size_t len)
{
	for (const char *at = data; len;) {
		ssize_t n = write(fd, at, len);

		if (n < 0)
			return bad(errno == ENOSPC ? &CARD_FULL : &OURS, "writing failed: %s", strerror(errno));
		at += n;
		len -= n;
	}
	return 0;
}

/* Makes the file TO with FROM's contents: whole, or not at all. */
static int copy_note(const char *from, const char *to)
{
	char text[1024], part[256];
	int fd, failed;

	contents(from, text, sizeof(text));
	snprintf(part, sizeof(part), "%s.part", to);
	fd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return bad(&OURS, "%s: %s", part, strerror(errno));
	failed = write_all(fd, text, strlen(text)) || (fsync(fd) && bad(&OURS, "%s: %s", part, strerror(errno)));
	close(fd);
	return failed ? -1 : rename(part, to) ? bad(&OURS, "%s: %s", to, strerror(errno)) : 0;
}

static void remove_tree(const char *path)
{
	DIR *dir = opendir(path);
	struct dirent *entry;

	while (dir && (entry = readdir(dir))) {
		char inner[600];

		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		snprintf(inner, sizeof(inner), "%s/%s", path, entry->d_name);
		if (unlink(inner))
			remove_tree(inner);
	}
	if (dir)
		closedir(dir);
	rmdir(path);
}

/* ---------- the download ---------- */

struct source {
	int fd;
	WOLFSSL_CTX *tls;
	WOLFSSL *connection;   /* NULL: a file on the card */
};

static int connect_to(const char *host, const char *port)
{
	struct addrinfo want = { .ai_socktype = SOCK_STREAM }, *all;
	struct timeval wait = { .tv_sec = 30 };
	int fd = -1;

	if (getaddrinfo(host, port, &want, &all))
		return bad(&OFFLINE, "%s is not found", host);
	for (struct addrinfo *a = all; a && fd < 0; a = a->ai_next) {
		fd = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
		if (fd < 0)
			continue;
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
		setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
		if (connect(fd, a->ai_addr, a->ai_addrlen)) {
			close(fd);
			fd = -1;
		}
	}
	freeaddrinfo(all);
	return fd < 0 ? bad(&OFFLINE, "%s: %s", host, strerror(errno)) : fd;
}

static void close_source(struct source *s)
{
	if (s->connection)
		wolfSSL_free(s->connection);
	if (s->tls)
		wolfSSL_CTX_free(s->tls);
	if (s->fd >= 0)
		close(s->fd);
}

/* Asks for the address ("https://host/path") and reads up to where the file begins. */
static int ask_server(struct source *s, const char *address)
{
	char host[128], text[2048];
	const char *path;
	size_t n = 0;
	int got;

	if (sscanf(address, "https://%127[^/]", host) != 1)
		return bad(&OURS, "%s is not an address of a server", address);
	path = address + strlen("https://") + strlen(host);
	if ((s->fd = connect_to(host, "443")) < 0)
		return -1;
	wolfSSL_Init();
	s->tls = wolfSSL_CTX_new(wolfTLS_client_method());
	if (!s->tls || wolfSSL_CTX_load_verify_locations(s->tls, "/etc/ssl/certs/ca-certificates.crt", NULL) != WOLFSSL_SUCCESS)
		return bad(&OURS, "the list of trusted servers cannot be read");
	s->connection = wolfSSL_new(s->tls);
	if (!s->connection || wolfSSL_UseSNI(s->connection, WOLFSSL_SNI_HOST_NAME, host, strlen(host)) != WOLFSSL_SUCCESS ||
	    wolfSSL_check_domain_name(s->connection, host) != WOLFSSL_SUCCESS || wolfSSL_set_fd(s->connection, s->fd) != WOLFSSL_SUCCESS)
		return bad(&OURS, "no secure connection could be set up");
	if (wolfSSL_connect(s->connection) != WOLFSSL_SUCCESS) {
		int error = wolfSSL_get_error(s->connection, 0), silent;

		silent = error == WOLFSSL_ERROR_WANT_READ || error == SOCKET_ERROR_E || error == SOCKET_PEER_CLOSED_E;
		return bad(silent ? &OFFLINE : &NOT_PROVEN, "%s: TLS error %d", host, error);
	}
	snprintf(text, sizeof(text), "GET %s HTTP/1.1\r\nHost: %s\r\nAccept: */*\r\nConnection: close\r\n\r\n", path, host);
	if (wolfSSL_write(s->connection, text, strlen(text)) != (int)strlen(text))
		return bad(&OFFLINE, "%s ended the connection", host);
	/* The answer's lines, a letter at a time: what follows them is the file. */
	do {
		got = wolfSSL_read(s->connection, text + n, 1);
		n += got > 0;
		text[n] = 0;
	} while (got > 0 && n < sizeof(text) - 1 && !strstr(text, "\r\n\r\n"));
	if (sscanf(text, "HTTP/1.%*d %d", &got) != 1 || !strstr(text, "\r\n\r\n"))
		return bad(&OFFLINE, "%s gave no answer", host);
	if (got == 404 || got == 410)
		return bad(&GONE, "%s: error %d", address, got);
	if (got != 200)
		return bad(&SERVER, "%s: error %d", address, got);
	return 0;
}

static ssize_t read_source(struct source *s, void *data, size_t len)
{
	return s->connection ? wolfSSL_read(s->connection, data, len) : read(s->fd, data, len);
}

/* The app's package, SIZE bytes, checked: what is done with it relies on that. NULL if it is not to be had. */
static unsigned char *fetch(long *size)
{
	struct source s = { .fd = open(FROM_CARD, O_RDONLY | O_CLOEXEC) };
	char wanted[1024], address[512], sha[65], is[65] = "", text[100];
	unsigned char digest[32], *package = NULL;
	long done = 0;
	int failed = 0, from_card = s.fd >= 0;

	if (sscanf(contents(APP, wanted, sizeof(wanted)), "%511s %ld %64s", address, size, sha) != 3)
		failed = bad(&OURS, APP " does not name an app");
	else if (!(package = malloc(*size)))
		failed = bad(&OURS, "there is too little memory for the app's package");
	if (!failed)
		fprintf(stderr, "stremio-start: the app comes from %s\n", from_card ? FROM_CARD : address);
	if (!failed && !from_card) {
		gx_start_say("Connecting to Stremio's server", -1);
		failed = ask_server(&s, address);
	}
	while (!failed && done < *size) {
		ssize_t n = read_source(&s, package + done, *size - done < PIECE ? *size - done : PIECE);

		if (n <= 0) {
			failed = bad(from_card ? &OTHER_ON_CARD : &STOPPED, "the app ends after %ld of %ld bytes", done, *size);
			break;
		}
		done += n;
		snprintf(text, sizeof(text), "%s Stremio\n\n%ld of %ld MB", from_card ? "Copying" : "Downloading", done >> 20, *size >> 20);
		gx_start_say(text, done * 100 / *size);
	}
	close_source(&s);
	if (!failed) {
		wc_Sha256Hash(package, *size, digest);
		for (int i = 0; i < 32; i++)
			sprintf(is + 2 * i, "%02x", digest[i]);
		if (strcmp(is, sha))
			failed = bad(from_card ? &OTHER_ON_CARD : &OTHER_APP, "the app's SHA-256 is %s", is);
	}
	if (failed) {
		free(package);
		return NULL;
	}
	return package;
}

/* ---------- unpacking ---------- */

static unsigned u16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned u32(const unsigned char *p) { return u16(p) | (unsigned)u16(p + 2) << 16; }
static void put16(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void put32(unsigned char *p, unsigned v) { put16(p, v); put16(p + 2, v >> 16); }

/* SIZE bytes of the package, plain or deflated (METHOD), written plain to OUT. */
static int unpack(unsigned char *from, unsigned size, int method, int out)
{
	static unsigned char to[PIECE];
	z_stream z = { .next_in = from, .avail_in = size };
	int state, failed = 0;

	if (!method)
		return write_all(out, from, size);
	state = method == Z_DEFLATED ? inflateInit2(&z, -MAX_WBITS) : Z_DATA_ERROR;
	while (!failed && state == Z_OK) {
		z.next_out = to;
		z.avail_out = PIECE;
		state = inflate(&z, Z_NO_FLUSH);
		failed = write_all(out, to, PIECE - z.avail_out);
	}
	inflateEnd(&z);
	return !failed && state != Z_STREAM_END ? bad(&OURS, "the app's package cannot be unpacked (%d)", state) : failed;
}

/*
 * The app from its PACKAGE, SIZE bytes: its libraries and FONT as files, and all but the libraries as a package of its own, stored
 * instead of compressed, each file on a multiple of 4: the runtime then uses the code in it in place. build/image/store.py does the same.
 */
static int unpack_app(unsigned char *package, long size)
{
	static const char libraries[] = "lib/arm64-v8a/";
	unsigned char *end = package + size - 22, *p = package + u32(end + 16);
	unsigned char last[22] = { 0x50, 0x4b, 5, 6 }, *list = malloc(u32(end + 12)), *q = list;
	unsigned count = u16(end + 10), listed = 0;
	int apk = open(APK, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	int failed = !list ? bad(&OURS, "there is too little memory to unpack the app") : apk < 0 ? bad(&OURS, APK ": %s", strerror(errno)) : 0;

	for (unsigned i = 0; !failed && i < count; i++, p += 46 + u16(p + 28) + u16(p + 30) + u16(p + 32)) {
		int method = u16(p + 10), name_len = u16(p + 28);
		unsigned packed = u32(p + 20);
		unsigned char *local = package + u32(p + 42), *data = local + 30 + u16(local + 26) + u16(local + 28);
		const char *name = (char *)p + 46;
		int library = !strncmp(name, libraries, strlen(libraries)), font = name_len == strlen(FONT) && !strncmp(name, FONT, name_len);

		gx_start_say("Unpacking Stremio", i * 100 / count);
		if (library || font) {
			char path[600];
			int file;

			if (library)
				snprintf(path, sizeof(path), HOME_DIR "/lib/%.*s", name_len - (int)strlen(libraries), name + strlen(libraries));
			else
				snprintf(path, sizeof(path), HOME_DIR "/" FONT);
			file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
			failed = file < 0 ? bad(&OURS, "%s: %s", path, strerror(errno)) : unpack(data, packed, method, file);
			close(file);
		}
		if (!library && !failed) {
			unsigned char head[30] = { 0x50, 0x4b, 3, 4, 20 }, extra[8] = { 0xff, 0xff };
			long start = lseek(apk, 0, SEEK_CUR);
			unsigned pad = -(start + 30 + name_len) & 3;

			if (pad)
				pad += 4;   /* an extra field has four bytes of its own at least */
			put16(extra + 2, pad ? pad - 4 : 0);
			put16(head + 12, 1 << 5 | 1);   /* 1 January 1980 */
			memcpy(head + 14, p + 16, 12);   /* the sum, and the plain size twice */
			memcpy(head + 18, p + 24, 4);
			put16(head + 26, name_len);
			put16(head + 28, pad);
			failed = write_all(apk, head, 30) || write_all(apk, name, name_len) || write_all(apk, extra, pad) ||
				 unpack(data, packed, method, apk);
			memset(q, 0, 46);
			put32(q, 0x02014b50);
			memcpy(q + 6, head + 4, 26);   /* the same again */
			put16(q + 4, 20);
			put16(q + 30, 0);
			put32(q + 42, start);
			memcpy(q + 46, name, name_len);
			q += 46 + name_len;
			listed++;
		}
	}
	put16(last + 8, listed);
	put16(last + 10, listed);
	put32(last + 12, q - list);
	put32(last + 16, lseek(apk, 0, SEEK_CUR));
	failed = failed || write_all(apk, list, q - list) || write_all(apk, last, sizeof(last));
	free(list);
	close(apk);
	return failed;
}

/* The tree FROM as the new one TO, with what Stremio has in its data: folders, files and links. */
static int copy_tree(const char *from, const char *to)
{
	static char piece[PIECE];
	struct dirent *entry;
	DIR *dir = opendir(from);
	int failed = 0;

	if (!dir || mkdir(to, 0755))
		failed = bad(&OURS, "%s to %s: %s", from, to, strerror(errno));
	while (!failed && (entry = readdir(dir))) {
		char a[600], b[600], link[600];
		struct stat st;
		ssize_t n;

		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		snprintf(a, sizeof(a), "%s/%s", from, entry->d_name);
		snprintf(b, sizeof(b), "%s/%s", to, entry->d_name);
		if (lstat(a, &st)) {
			failed = bad(&OURS, "%s: %s", a, strerror(errno));
		} else if (S_ISDIR(st.st_mode)) {
			failed = copy_tree(a, b);
		} else if (S_ISLNK(st.st_mode)) {
			n = readlink(a, link, sizeof(link) - 1);
			link[n > 0 ? n : 0] = 0;
			if (symlink(link, b))
				failed = bad(&OURS, "%s: %s", b, strerror(errno));
		} else if (S_ISREG(st.st_mode)) {
			int in = open(a, O_RDONLY | O_CLOEXEC), out = open(b, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, st.st_mode & 0777);

			if (in < 0 || out < 0)
				failed = bad(&OURS, "%s to %s: %s", a, b, strerror(errno));
			while (!failed && (n = read(in, piece, PIECE)))
				failed = n < 0 ? bad(&OURS, "%s: %s", a, strerror(errno)) : write_all(out, piece, n);
			close(in);
			close(out);
		}
	}
	if (dir)
		closedir(dir);
	return failed;
}

/* Another version of the app is to take the place of the one in HOME_DIR. */
static int keep_data(void)
{
	if (access(HOME_DIR "/app", F_OK))
		return 0;   /* there is none, or this was done before the last try */
	if (same(APP, OLD_DATA "/app")) {
		if (!access(OLD_DATA "/d", F_OK)) {
			fprintf(stderr, "stremio-start: the data of the version before are back\n");
			remove_tree(DATA);
			if (rename(OLD_DATA "/d", DATA))
				return bad(&OURS, OLD_DATA ": %s", strerror(errno));
		}
		remove_tree(OLD_DATA);
		return 0;
	}
	remove_tree(OLD_DATA);
	if (access(DATA, F_OK))
		return 0;
	if (mkdir(OLD_DATA, 0755))
		return bad(&OURS, OLD_DATA ": %s", strerror(errno));
	return copy_tree(DATA, OLD_DATA "/d") || copy_note(HOME_DIR "/app", OLD_DATA "/app") ? -1 : 0;
}

static int get_app(void)
{
	struct statvfs disk;
	unsigned char *package;
	long size;
	int failed;

	if (keep_data())
		return -1;
	unlink(HOME_DIR "/app");   /* first of all: with it keep_data() would do its work again after a power cut */
	remove_tree(HOME_DIR);
	remove_tree(CACHE);
	mkdir(HOME_DIR, 0755);
	mkdir(HOME_DIR "/lib", 0755);
	mkdir(HOME_DIR "/assets", 0755);
	if (statvfs(HOME_DIR, &disk) || disk.f_bavail * disk.f_frsize < 230 << 20)
		return bad(&CARD_FULL, "%s: %ld MB are free", HOME_DIR, (long)(disk.f_bavail * disk.f_frsize >> 20));
	package = fetch(&size);
	if (!package)
		return -1;
	failed = unpack_app(package, size);
	free(package);
	if (failed)
		return -1;
	sync();
	return copy_note(APP, HOME_DIR "/app");
}

/* ---------- compiling ---------- */

/* dex2oat in this program's place, and then this program again, with the arguments ARGV: it finds DEX2OAT_RESULT. */
static int compile(char **argv)
{
	static char options[8192], out[] = "--oat-file=" HOME_DIR "/new/stremio-tv.odex", threads[16];
	char *args[256];
	int n = 0;

	remove_tree(HOME_DIR "/new");
	remove_tree(HOME_DIR "/oat");
	if (mkdir(HOME_DIR "/new", 0755) || mkdir(HOME_DIR "/oat", 0755))
		return bad(&OURS, HOME_DIR ": %s", strerror(errno));
	if (copy_note(LAYER, HOME_DIR "/new/layer"))
		return -1;
	args[n++] = "/usr/bin/dex2oat";
	for (char *line = strtok(contents(COMPILER, options, sizeof(options)), "\n"); line && n < 120; line = strtok(NULL, "\n"))
		args[n++] = line;
	snprintf(threads, sizeof(threads), "-j%ld", sysconf(_SC_NPROCESSORS_ONLN));
	args[n++] = threads;
	args[n++] = out;
	args[n++] = "--";
	for (int i = 0; argv[i] && n < 255; i++)
		args[n++] = argv[i];
	args[n] = NULL;
	gx_start_say("Preparing Stremio for this console\n\nThis takes a few seconds and is done once for each version.", -1);
	execv(args[0], args);
	return bad(&OURS, "%s: %s", args[0], strerror(errno));
}

/* dex2oat is done. */
static int compiled(const char *result)
{
	unsetenv("DEX2OAT_RESULT");
	if (strcmp(result, "0"))
		return bad(&OURS, "dex2oat: %s", result);
	sync();
	if (rename(HOME_DIR "/new", HOME_DIR "/oat/arm64"))
		return bad(&OURS, HOME_DIR "/oat: %s", strerror(errno));
	sync();
	return 0;
}

/* Where the layer keeps the app's data, and looks for its libraries. On a data disk of a test build the link leads into the image. */
static void link_libraries(void)
{
	static const char link[] = DATA "/stremio-tv.apk_/lib", libraries[] = HOME_DIR "/lib";
	char now[64] = "";

	mkdir("/root/.cache", 0755);
	mkdir(DATA, 0755);
	mkdir(DATA "/stremio-tv.apk_", 0755);
	if (readlink(link, now, sizeof(now) - 1) > 0 && !strcmp(now, libraries))
		return;
	unlink(link);
	if (symlink(libraries, link))
		fprintf(stderr, "stremio-start: no link to the app's libraries: %s\n", strerror(errno));
}

int main(int argc, char **argv)
{
	const char *result = getenv("DEX2OAT_RESULT"), *program = getenv("GX_VERSION");
	char ours[16];
	int failed;

	if (argc < 2) {
		fprintf(stderr, "stremio-start PROGRAM [ARGUMENT]...\n");
		return 2;
	}
	contents(VERSION, ours, sizeof(ours));
	ours[strcspn(ours, "\n")] = 0;
	if (!program || strcmp(program, ours)) {
		bad(&MIXED, "the program is version %s, the image %s", program ? program : "unknown", ours);
		gx_start_ask(problem->text, problem->again);
		return 0;
	}
	/* Not for this program, but for those after it: before libc_bio, some of whose functions it replaces (src/libc/shim.c), and before
	 * the runtime (src/artcore.cc). */
	setenv("LD_PRELOAD", "/usr/lib/libcshim.so.0:/usr/lib/art/libartcore.so", 0);
	failed = result ? compiled(result) : 0;
	for (;;) {
		if (!failed && (!same(APP, HOME_DIR "/app") || access(HOME_DIR "/" FONT, F_OK)))   /* the first builds of 1.0.0 did not take it out */
			failed = get_app();
		if (!failed && !same(LAYER, HOME_DIR "/oat/arm64/layer"))
			failed = compile(argv);
		if (!failed)
			break;
		if (!gx_start_ask(problem->text, problem->again))
			return 0;   /* closed by the user: nothing to complain about */
		failed = 0;
	}
	link_libraries();
	gx_start_say("Starting", -1);
	execv(argv[1], argv + 1);
	fprintf(stderr, "stremio-start: %s: %s\n", argv[1], strerror(errno));
	return 1;
}
