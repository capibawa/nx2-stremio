/* The scenes that test.c draws: a window with see-through parts and a film, in each way that a film's colours come. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "picture.h"
#include "wl.h"

struct scene {
	const char *name;
	int width, height;              /* of the screen */
	int film, turned, dovi, hdr;
	int film_width, film_height, left, top, right, bottom;
	int space, transfer, primaries, full_range;
	float light;
};
#define ALL 0, 0, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT
static const struct scene scenes[] = {
	{ "window", 1920, 1080, .light = 1 },
	{ "window-dim", 1920, 1080, .light = 0.4f },
	{ "window-4k", 3840, 2160, .light = 1 },
	{ "bt709", 1920, 1080, 1, 0, 0, 0, 640, 360, ALL, GX_BT709, 0, 0, 0, 1 },
	{ "bt601-full", 1280, 720, 1, 0, 0, 0, 640, 360, 100, 200, 900, 650, 0, 0, 0, 1, 1 },
	{ "turned-1", 1920, 1080, 1, 1, 0, 0, 640, 360, 600, 0, 1200, 1080, GX_BT709, 0, 0, 0, 1 },
	{ "turned-2", 1920, 1080, 1, 2, 0, 0, 640, 360, ALL, GX_BT709, 0, 0, 0, 1 },
	{ "turned-3", 1920, 1080, 1, 3, 0, 0, 640, 360, 600, 0, 1200, 1080, GX_BT709, 0, 0, 0, 1 },
	{ "large-film", 1280, 720, 1, 0, 0, 0, 3840, 2160, ALL, GX_BT709, 0, 0, 0, 1 },
	{ "wide-gamma", 1920, 1080, 1, 0, 0, 0, 640, 360, ALL, GX_BT2020, 0, GX_BT2020, 0, 1 },
	{ "pq", 1920, 1080, 1, 0, 0, 0, 640, 360, ALL, GX_BT2020, GX_PQ, GX_BT2020, 0, 1 },
	{ "hlg", 1920, 1080, 1, 0, 0, 0, 640, 360, ALL, GX_BT2020, GX_HLG, GX_BT2020, 0, 1 },
	{ "dovi", 1920, 1080, 1, 0, 1, 0, 640, 360, ALL, GX_BT2020, GX_PQ, GX_BT2020, 1, 1 },
	{ "pq-hdr", 1920, 1080, 1, 0, 0, 1, 640, 360, 0, 140, 1920, 940, GX_BT2020, GX_PQ, GX_BT2020, 0, 1 },
	{ "hlg-hdr", 3840, 2160, 1, 0, 0, 1, 640, 360, ALL, GX_BT2020, GX_HLG, GX_BT2020, 0, 1 },
	{ "dovi-hdr", 1920, 1080, 1, 0, 1, 1, 640, 360, ALL, GX_BT2020, GX_PQ, GX_BT2020, 1, 1 },
};
#define SCENES (int)(sizeof(scenes) / sizeof(scenes[0]))
enum { PEAK = 1000, WHITE = 250 };

/* Blue first, its alpha in the colours: a frame that is there, a part that is half there, and nothing in the middle. */
static uint8_t *scene_window(int film)
{
	uint8_t *pixels = calloc(WL_SCREEN_WIDTH * WL_SCREEN_HEIGHT, 4);

	for (int y = 0; y < WL_SCREEN_HEIGHT; y++)
		for (int x = 0; x < WL_SCREEN_WIDTH; x++) {
			uint8_t *p = pixels + (y * WL_SCREEN_WIDTH + x) * 4;
			int a = !film || y < 100 ? 255 : y > WL_SCREEN_HEIGHT - 200 ? 128 : 0;

			p[0] = (x * 255 / WL_SCREEN_WIDTH) * a / 255;
			p[1] = (y * 255 / WL_SCREEN_HEIGHT) * a / 255;
			p[2] = ((x / 40 + y / 40) % 2 * 255) * a / 255;
			p[3] = a;
		}
	return pixels;
}

static struct picture scene_film(const struct scene *s, unsigned serial)
{
	int w = s->film_width, h = s->film_height;
	struct picture p = {
		.width = w, .height = h, .left = s->left, .top = s->top, .right = s->right, .bottom = s->bottom, .turned = s->turned,
		.colours = { .space = s->space, .transfer = s->transfer, .primaries = s->primaries, .full_range = s->full_range },
		.has_dovi = s->dovi, .serial = serial,
	};
	uint8_t *uv;

	p.y = picture_room(&p.room, w * h * 3 / 2);
	uv = p.y + w * h;

	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			p.y[y * w + x] = 16 + 219 * ((x * 8 / w % 2) ? x : y) / ((x * 8 / w % 2) ? w : h);
	for (int y = 0; y < h / 2; y++)
		for (int x = 0; x < w / 2; x++) {
			uv[(y * (w / 2) + x) * 2] = 128 + (int)(80 * sin(x * 12.0 / w));
			uv[(y * (w / 2) + x) * 2 + 1] = 128 + (int)(80 * cos(y * 12.0 / h));
		}
	if (s->dovi) {   /* numbers of about the size that real ones have */
		static const float to_eye[9] = { 1, 1, 1, 0.0976f, -0.1139f, 0.0326f, 0.2052f, 0.1332f, -0.6769f };
		static const float to_light[9] = { 3.0644f, -0.6585f, -0.0077f, -2.1652f, 1.8076f, -0.0935f, 0.1008f, -0.1491f, 1.1012f };

		for (int c = 0; c < 3; c++) {
			for (int i = 0; i < 8; i++) {
				float x = i < 4 ? i / 4.0f : 2, steeper = 0.1f * i;   /* and where they meet the same */
				memcpy(p.dovi.bends[c][i], (float[]){ x, -0.1f * i * (i + 1) / 8, 0.8f + steeper, 0.02f }, 16);
			}
			for (int i = 0; i < 6; i++)
				memcpy(p.dovi.mixes[c][i], (float[]){ i ? 0 : 0.01f, 0.3f / (i + 1), 0.25f / (i + 1), 0.2f / (i + 1) }, 16);
			p.dovi.mixed[c] = c == 1;
		}
		memcpy(p.dovi.offset, (float[]){ 0, 0.5f, 0.5f }, 12);
		memcpy(p.dovi.to_eye, to_eye, 36);
		memcpy(p.dovi.to_bt2020, to_light, 36);
	}
	return p;
}

static void scene_write(const char *folder, const struct scene *s, const uint8_t *rgba)
{
	char path[200];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s.rgba", folder, s->name);
	f = fopen(path, "wb");
	fwrite(rgba, 4, (size_t)s->width * s->height, f);
	fclose(f);
}
