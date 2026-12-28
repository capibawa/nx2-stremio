/*
 * print.c - what the guest prints, on its way into the log.
 *
 * People pass that log on when something goes wrong, and the addresses in it
 * work like keys: a link from a debrid service, or an add-on's with the
 * account in it, opens for anybody. Of an address only the server is kept, and
 * of its name the last two parts: a hosted add-on can have its user's name
 * before them.
 *
 * Addresses come plain, in JSON with its slashes escaped, and as a part of
 * another address, encoded once or twice. Stremio's own server prints what it
 * is asked for, with the film in it, or the torrent.
 */
#include <ctype.h>
#include <string.h>
#include <strings.h>
#include "gx.h"

/* What stands before a server's name. */
static const char *const marks[] = {
	"://", ":\\/\\/", "%3a%2f%2f", "%253a%252f%252f",
	/* messages of Java's and OkHttp's */
	"resolve host \"", "failed to connect to /", "failed to connect to ", "Hostname ",
	/* Stremio's server; the first part of the path is taken for the name */
	"-> GET /", "-> HEAD /", "-> POST /",
};

/* The length of the mark at s, or 0. */
static size_t mark_at(const char *s, size_t len)
{
	for (size_t i = 0; i < sizeof(marks) / sizeof(marks[0]); i++) {
		size_t n = strlen(marks[i]);

		if (len >= n && !strncasecmp(s, marks[i], n))
			return n;
	}
	return 0;
}

/* A torrent's hash: a word of 40 hexadecimal digits. */
static int is_hash(const char *s, size_t len)
{
	size_t n = 0;

	while (n < len && isxdigit((unsigned char)s[n]))
		n++;
	return n == 40 && (n == len || !isalnum((unsigned char)s[n]));
}

/* Not at an apostrophe: addresses have them as they are, in a film's name. */
static int ends_address(char c)
{
	return (unsigned char)c <= ' ' || strchr("\"<>", c);
}

struct printed {
	int fd;
	size_t len;
	char text[512];
};

static void print(struct printed *p, const char *s, size_t len)
{
	while (len) {
		size_t n = sizeof(p->text) - p->len;

		if (n > len)
			n = len;
		memcpy(p->text + p->len, s, n);
		p->len += n;
		s += n;
		len -= n;
		if (p->len == sizeof(p->text)) {
			host_console_write(p->fd, p->text, p->len);
			p->len = 0;
		}
	}
}

/* A server's name, and its port. */
static void print_server(struct printed *p, const char *s, size_t len)
{
	const char *port = memchr(s, ':', len);
	size_t from = port ? (size_t)(port - s) : len;

	for (int dots = 0; from; from--)
		if (s[from - 1] == '.' && ++dots == 2)
			break;
	if (from)
		print(p, "*.", 2);
	print(p, s + from, len - from);
}

/* write() and writev() to the console, 1 or 2. Returns how much that was. */
long gx_print(int fd, const struct gx_iovec *iov, int count)
{
	/* Within an address, past the server: 1 until something was left out.
	 * It may go on in the thread's next write(), as the C library cuts long
	 * lines, and prints what it does not buffer in pieces. */
	static __thread int hiding;
	struct printed p = { .fd = fd };
	long total = 0;

	for (int piece = 0; piece < count; piece++) {
		const char *s = iov[piece].base;
		size_t len = iov[piece].len;

		total += len;
		for (size_t i = 0; i < len;) {
			size_t n, server, end;

			if (hiding && !ends_address(s[i])) {
				if (hiding == 1)
					print(&p, "/...", 4);
				hiding = 2;
				i++;
				continue;
			}
			hiding = 0;
			if ((!i || !isalnum((unsigned char)s[i - 1])) && is_hash(s + i, len - i)) {
				print(&p, "...", 3);
				i += 40;
				continue;
			}
			n = mark_at(s + i, len - i);
			if (!n) {
				print(&p, s + i++, 1);
				continue;
			}
			print(&p, s + i, n);
			i += n;
			/* A name and a password may stand before the server. */
			for (server = end = i; end < len && !ends_address(s[end]) && !strchr("/?#%\\", s[end]); end++)
				if (s[end] == '@')
					server = end + 1;
			if (is_hash(s + server, end - server))
				print(&p, "...", 3);
			else
				print_server(&p, s + server, end - server);
			/* Without a server it is a file of our own. */
			hiding = end > i || end == len;
			i = end;
		}
	}
	if (p.len)
		host_console_write(p.fd, p.text, p.len);
	return total;
}
