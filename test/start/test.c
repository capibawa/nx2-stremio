#include <switch.h>
#include <math.h>
#include <string.h>
#include "splash.h"
int wl_width = 1280, wl_height = 720; float wl_scale = 1.5f; int wl_portrait(void) { return 0; }
static u64 now = 1;
u64 host_now_ns(void) { return now; }
void host_log(const char *f, ...) { (void)f; }
u64 nx_screen_show_start(const u32 *pixels, int width, int height);
#include "host.inc"   /* what start.c draws the start screen with */

enum { WIDTH = SPLASH_WIDTH, HEIGHT = SPLASH_HEIGHT };
static u32 picture[WIDTH * HEIGHT];

/* The start screen's pictures end here. */
u64 nx_screen_show_start(const u32 *pixels, int width, int height)
{
	now += 120000000;
	return pixels != picture || width != WIDTH || height != HEIGHT ? exit(1), 1 : 0;
}

/* t < TEXTS: a line "done|buttons|text" each, \n written as such; each is there for some seconds, pictures s0.ppm ... */
int main(void)
{
	static char text[600];
	char l[600];

	start_picture = picture;
	if (splash_open())
		return 1;
	for (int i = 0; fgets(l, sizeof(l), stdin); i++) {
		char n[20], *o = text, *b, *w; FILE *f;
		l[strcspn(l, "\n")] = 0;
		for (char *c = l; *c; c++) if (c[0] == '\\' && c[1] == 'n') { *o++ = '\n'; c++; } else *o++ = *c;
		*o = 0; b = strchr(text, '|'); *b++ = 0; w = strchr(b, '|'); *w++ = 0;
		start_done = atoi(text); strcpy(start_text, w); start_buttons = *b ? strdup(b) : NULL;
		for (int k = 0; k < 31; k++)
			start_screen_draw();
		free((char *)start_buttons);
		snprintf(n, 20, "s%d.ppm", i); f = fopen(n, "wb"); fprintf(f, "P6 1920 1080 255\n");
		for (int k = 0; k < WIDTH * HEIGHT; k++) fwrite(&picture[k], 1, 3, f);
		fclose(f);
	}
	start_ends = 1;
	for (int k = 0; k < 9 && start_ends < 2; k++)
		start_screen_draw();
	for (int k = 0; k < WIDTH * HEIGHT; k++)
		if (picture[k] != 0xFF000000u) { printf("not black at the end\n"); return 1; }
	splash_close();
	return start_ends != 2;
}
