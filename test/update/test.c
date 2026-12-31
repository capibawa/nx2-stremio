/* test begin|screen|none|later|install|back|watch|stop: update.c's functions, a process each, as the console's starts are */
#include <string.h>
#include <stdarg.h>
#include "update.c"
void host_log(const char *format, ...) { va_list a; va_start(a, format); vfprintf(stderr, format, a); va_end(a); }
int main(int argc, char **argv)
{
	static const char *const say[] = { "nothing", "offered", "did not start", "had no screen" };
	char version[16] = "";
	int what = update_begin(version);

	(void)argc;
	if (!strcmp(argv[1], "screen"))
		update_has_screen();
	if (!strcmp(argv[1], "begin") || !strcmp(argv[1], "screen")) {
		printf("%s%s%s\n", say[what], version[0] ? " " : "", version);
	} else if (!strcmp(argv[1], "none")) {
		printf("%d\n", update_has_no_screen());
	} else if (!strcmp(argv[1], "later")) {
		update_later();
	} else if (!strcmp(argv[1], "back")) {
		printf("%d\n", update_go_back());
	} else if (!strcmp(argv[1], "watch")) {
		update_watch();
		threadWaitForExit(&worker);
	} else {
		struct update_status s;

		update_install();
		do {
			usleep(20000);
			update_status(&s);
			if (!strcmp(argv[1], "stop") && s.done > 100000)
				update_cancel();
		} while (s.state < UPDATE_INSTALLED);
		printf("%s\n", s.state == UPDATE_INSTALLED ? "installed" : strtok((char *)strdup(s.error), "\n"));
		update_cancel();
	}
	return 0;
}
