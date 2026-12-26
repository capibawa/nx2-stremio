/* What gx/print.c lets through:
 * gcc -Wall -fsanitize=address,undefined -I../../gxsrc/gx test.c ../../gxsrc/gx/print.c -o test && ./test */
#include <stdio.h>
#include <string.h>
#include "gx.h"

static char said[8192];
static size_t said_len;

void host_console_write(int fd, const void *buf, size_t len)
{
	memcpy(said + said_len, buf, len);
	said_len += len;
}

static int failed;

static void check(const char *const *pieces, const char *expected)
{
	struct gx_iovec iov[4];
	int count = 0;
	long total = 0;

	for (; pieces[count]; count++) {
		/* as it comes from the guest: without a zero at the end */
		iov[count].len = strlen(pieces[count]);
		iov[count].base = memcpy(__builtin_malloc(iov[count].len + !iov[count].len), pieces[count], iov[count].len);
		total += iov[count].len;
	}
	said_len = 0;
	if (gx_print(2, iov, count) != total) {
		printf("FAIL: not all was taken of: %s\n", pieces[0]);
		failed = 1;
	}
	said[said_len] = 0;
	if (strcmp(said, expected)) {
		printf("FAIL: %s\n  became %s\n  not    %s\n", pieces[0], said, expected);
		failed = 1;
	}
	for (int i = 0; i < count; i++)
		__builtin_free(iov[i].base);
}

/* NEXT: what the same thread writes after that. CHECK: a new line. */
#define NEXT(expected, ...) check((const char *const[]) { __VA_ARGS__, NULL }, expected)
#define CHECK(expected, ...) do { NEXT("\n", "\n"); NEXT(expected, __VA_ARGS__); } while (0)

int main(void)
{
	static char longer[3000], cut[3000];

	CHECK("I/Player(  100): Init\n", "I/Player(  100): Init\n");
	CHECK("open https://real.example/... now\n", "open https://real.example/d/KEY/film.mkv?t=KEY&x=1 now\n");
	CHECK("at https://real.example:8080/...", "at https://real.example:8080/KEY");
	CHECK("https://real.example\n", "https://real.example\n");
	CHECK("https://real.example/...", "https://real.example?token=KEY");
	CHECK("http://real.example/... http://b.example/...", "http://user:KEY@real.example/KEY http://b.example/KEY");
	CHECK("stremio://addon.example/...", "stremio://addon.example/KEY/manifest.json");
	CHECK("-> GET /opensubHash/...\n", "-> GET /opensubHash?videoUrl=https%3A%2F%2Freal.example%2Fd%2FKEY&y=KEY\n");
	CHECK("url=https%3A%2F%2Freal.example/...\n", "url=https%3A%2F%2Freal.example%2Fd%2FKEY&y=KEY\n");
	CHECK("url=https%253a%252F%252freal.example/... end", "url=https%253a%252F%252freal.example%252FKEY end");
	CHECK("{\"url\":\"https:\\/\\/real.example/...\",\"n\":1}", "{\"url\":\"https:\\/\\/real.example\\/KEY\",\"n\":1}");
	CHECK("<a href='https://real.example/...>", "<a href='https://real.example/KEY'>");
	CHECK("https://real.example/... end", "https://real.example/Singin'.in.the.Rain.mkv?t=KEY end");
	CHECK("jar:file:///data/app.apk!/classes.dex", "jar:file:///data/app.apk!/classes.dex");
	CHECK("100% :// 5%3", "100% :// 5%3");
	/* one line in pieces, as liblog and the C library write it */
	CHECK("E/Player(  100): https://real.example/...\n", "E/", "Player(  100): ", "https://real.example/d/", "KEY/film.mkv\n");
	/* and in several write()s */
	CHECK("https://real.example/...", "https://real.example/d/");
	NEXT("", "KEY");
	NEXT(" next https://real.exam", "/film.mkv next https://real.exam");
	NEXT("/...\n", "ple/KEY\n");
	CHECK("https://real.example", "https://real.example");
	NEXT("\nnext\n", "\nnext\n");
	/* a user's own name in the server's */
	CHECK("https://*.host.example/... end", "https://NAME-addon.host.example/KEY end");
	CHECK("http://*.7.8:7000/... end", "http://5.6.7.8:7000/KEY end");
	CHECK("Unable to resolve host \"*.host.example\": No address", "Unable to resolve host \"NAME.host.example\": No address");
	CHECK("failed to connect to *.host.example/... (port 443) from /10.0.2.15", "failed to connect to NAME.host.example/5.6.7.8 (port 443) from /10.0.2.15");
	CHECK("Failed to connect to /*.7.8:443\n", "Failed to connect to /5.6.7.8:443\n");
	CHECK("Hostname *.host.example not verified", "Hostname NAME.host.example not verified");
	/* which film, which torrent */
	CHECK("-> GET /local-addon/... \n", "-> GET /local-addon/stream/series/tt0000001%3A1%3A2.json \n");
	CHECK("-> GET /.../... bytes=0-\n", "-> GET /0123456789abcdef0123456789ABCDEF01234567/0?tr=udp bytes=0-\n");
	CHECK("-> GET /settings \n", "-> GET /settings \n");
	CHECK("Engine created for ...\n", "Engine created for 0123456789abcdef0123456789abcdef01234567\n");
	CHECK("at a.b(r8-map-id-538e1a7d5664857a3f3b46987800e9b74b967b84a35c0ef83bbb5b8fe9636ecd:21)", "at a.b(r8-map-id-538e1a7d5664857a3f3b46987800e9b74b967b84a35c0ef83bbb5b8fe9636ecd:21)");
	CHECK("", "");
	/* longer than what is gathered before it is given to the console */
	memset(longer, 'a', 2990);
	memcpy(longer + 500, " https://real.example/KEY/", 26);
	longer[2000] = ' ';
	memset(cut, 'a', 500);
	memcpy(cut + 500, " https://real.example/...", 25);
	memcpy(cut + 525, longer + 2000, 990);
	CHECK(cut, longer);

	printf("%s\n", failed ? "FAIL" : "PASS");
	return failed;
}
