#include <switch.h>
#include <math.h>
#include <string.h>
#include "overlay.h"
int wl_width = 1280, wl_height = 720; float wl_scale = 1.5f; int wl_portrait(void) { return 0; }
static u64 now = 1;
u64 host_now_ns(void) { return now; }
void host_log(const char *f, ...) { (void)f; }
#define __SWITCH2__
#include "host.inc"   /* what start.c draws and shows the start screen with */

enum { WIDTH = OVERLAY_START_WIDTH, HEIGHT = OVERLAY_START_HEIGHT, IMAGE = WIDTH * 1152 * 4 };
static u8 images[2][IMAGE], seen[2][IMAGE];
static u32 picture[WIDTH * HEIGHT];
static NWindow window;

/* The console's block-linear layout: blocks of 64 bytes x 128 rows, in them pieces of 64 x 8. */
u32 cpuwinPixelOffset(u32 width, u32 x, u32 y)
{
	u32 b = x * 4;

	return (y / 128 * (width / 16) + b / 64) * 8192 + y % 128 / 8 * 512 + ((b & 32) << 3 | (y & 6) << 5 | (b & 16) << 1 | (y & 1) << 4 | (b & 15));
}
void *framebufferBegin(Framebuffer *f, u32 *stride) { (void)f; window.cur_slot ^= 1; now += 120000000; *stride = WIDTH * 4; return picture; }
void armDCacheFlush(void *from, size_t size) { size_t at = (u8 *)from - images[0]; memcpy(seen[0] + at, from, size); }
CpuWindow *cpuwinGet(NWindow *w) { return (CpuWindow *)w; }
void diagAbortWithResult(Result r) { exit(r); }
/* The screen has to see the whole picture, whichever part of it was converted. */
Result cpuwinPresentImage(CpuWindow *w, u32 image)
{
	(void)w;
	for (int y = 0; y < HEIGHT; y++)
		for (int x = 0; x < WIDTH; x += 4)
			if (memcmp(seen[image] + cpuwinPixelOffset(WIDTH, x, y), &picture[y * WIDTH + x], 16)) { printf("%s: the screen has something else at %d, %d\n", nx_start_text, x, y); return 1; }
	return 0;
}

/* t < TEXTS: a line "done|buttons|text" each, \n written as such; each is there for some seconds, pictures s0.ppm ... */
int main(void)
{
	static char text[600];
	char l[600];

	start_screen = (Framebuffer){ &window, images, IMAGE };
	if (overlay_start_open())
		return 1;
	for (int i = 0; fgets(l, sizeof(l), stdin); i++) {
		char n[20], *o = text, *b, *w; FILE *f;
		l[strcspn(l, "\n")] = 0;
		for (char *c = l; *c; c++) if (c[0] == '\\' && c[1] == 'n') { *o++ = '\n'; c++; } else *o++ = *c;
		*o = 0; b = strchr(text, '|'); *b++ = 0; w = strchr(b, '|'); *w++ = 0;
		nx_start_done = atoi(text); strcpy(nx_start_text, w); start_buttons = *b ? strdup(b) : NULL;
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
	overlay_start_close();
	return start_ends != 2;
}
