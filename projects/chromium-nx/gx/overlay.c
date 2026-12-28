/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * overlay - the start screen: what is there before the program has its window, or when something is wrong. See overlay.h.
 */
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include FT_OUTLINE_H
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "overlay.h"
#include "beam.h"

/* RGBA in memory, R first; colours multiplied by their opacity. */
#define RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

/* The picture being drawn, and its size. */
static uint32_t *pixels;
static int pw, ph;

/* ---------- drawing ---------- */

/* A pixel of the picture. */
static inline void blend_px(int x, int y, uint32_t c, int a)
{
	uint32_t d, out = 0;

	if (x < 0 || y < 0 || x >= pw || y >= ph || a <= 0)
		return;
	if (a >= 255) {
		pixels[y * pw + x] = c;
		return;
	}
	d = pixels[y * pw + x];
	for (int s = 0; s < 32; s += 8)
		out |= ((((c >> s) & 0xFF) * a + ((d >> s) & 0xFF) * (255 - a)) / 255) << s;
	pixels[y * pw + x] = out;
}

static void rrect(int x, int y, int w, int h, int r, uint32_t c)
{
	if (r * 2 > h)
		r = h / 2;
	if (r * 2 > w)
		r = w / 2;
	for (int j = 0; j < h; j++)
		for (int i = 0; i < w; i++) {
			int dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0;
			int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
			int a = 255;

			if (dx && dy) {
				float d = sqrtf((dx - 0.5f) * (dx - 0.5f) + (dy - 0.5f) * (dy - 0.5f));

				if (d > r)
					continue;
				if (d > r - 1)
					a = (int)((r - d) * 255);
			}
			blend_px(x + i, y + j, c, a);
		}
}

static void circle(float cx, float cy, float r, uint32_t c)
{
	for (int y = (int)(cy - r - 1); y <= (int)(cy + r + 1); y++)
		for (int x = (int)(cx - r - 1); x <= (int)(cx + r + 1); x++) {
			float d = sqrtf((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));

			if (d < r + 0.5f)
				blend_px(x, y, c, d < r - 0.5f ? 255 : (int)((r + 0.5f - d) * 255));
		}
}

/* ---------- text ---------- */

static FT_Library ft;

struct glyph {
	FT_Face face;
	int size, part;   /* drawn so many quarters of a pixel further right */
	uint32_t cp;
	int w, h, left, top, adv;   /* adv: in 64ths of a pixel */
	unsigned char *bits;
};
#define GLYPHS 2048
static struct glyph glyphs[GLYPHS];

static void *ft_alloc(FT_Memory m, long size) { return malloc(size); }
static void ft_free(FT_Memory m, void *block) { free(block); }
static void *ft_realloc(FT_Memory m, long had, long size, void *block) { return realloc(block, size); }

/* What FT_Init_FreeType() does, with only the parts the console's font takes:
 * the others would bring a megabyte of code along (the automatic hinter alone
 * all of HarfBuzz). */
static int start_freetype(void)
{
	static struct FT_MemoryRec_ memory = { .alloc = ft_alloc, .free = ft_free, .realloc = ft_realloc };
	extern const FT_Module_Class tt_driver_class, cff_driver_class, psaux_module_class, pshinter_module_class,
				     sfnt_module_class, ft_smooth_renderer_class;
	static const FT_Module_Class *const parts[] = {
		&tt_driver_class, &cff_driver_class, &psaux_module_class, &pshinter_module_class,
		&sfnt_module_class, &ft_smooth_renderer_class,
	};

	if (ft)
		return 0;
	if (FT_New_Library(&memory, &ft))
		return -1;
	for (int i = 0; i < 6; i++)
		if (FT_Add_Module(ft, parts[i]))
			return -1;
	return 0;
}

static struct glyph *glyph(FT_Face from, uint32_t cp, int size, int part)
{
	unsigned h = (cp * 31 + size * 131 + part * 577) % GLYPHS;

	for (int i = 0; i < GLYPHS; i++, h = (h + 1) % GLYPHS) {
		struct glyph *g = &glyphs[h];

		if (g->face == from && g->size == size && g->cp == cp && g->part == part)
			return g;
		if (!g->size) {
			FT_GlyphSlot made = from->glyph;

			FT_Set_Pixel_Sizes(from, 0, size);
			if (FT_Load_Char(from, cp, FT_LOAD_NO_HINTING))
				return NULL;
			if (part)
				FT_Outline_Translate(&made->outline, part * 16, 0);
			if (FT_Render_Glyph(made, FT_RENDER_MODE_NORMAL))
				return NULL;
			g->bits = malloc(made->bitmap.width * made->bitmap.rows + 1);
			if (!g->bits)
				return NULL;
			g->face = from;
			g->size = size;
			g->part = part;
			g->cp = cp;
			g->w = made->bitmap.width;
			g->h = made->bitmap.rows;
			g->left = made->bitmap_left;
			g->top = made->bitmap_top;
			g->adv = made->linearHoriAdvance >> 10;
			for (int y = 0; y < g->h; y++)
				memcpy(g->bits + y * g->w, made->bitmap.buffer + y * made->bitmap.pitch, g->w);
			return g;
		}
	}
	return NULL;
}

/* The next character of UTF-8 (file names have any). */
static uint32_t next_cp(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	uint32_t cp = *p++;

	if (cp >= 0xF0 && p[0] && p[1] && p[2]) {
		cp = ((cp & 7) << 18) | ((p[0] & 63) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
		p += 3;
	} else if (cp >= 0xE0 && p[0] && p[1]) {
		cp = ((cp & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63);
		p += 2;
	} else if (cp >= 0xC0 && p[0]) {
		cp = ((cp & 31) << 6) | (p[0] & 63);
		p++;
	}
	*s = (const char *)p;
	return cp;
}

static void draw_glyph(const struct glyph *g, int x, int y, uint32_t c)
{
	for (int j = 0; j < g->h; j++)
		for (int i = 0; i < g->w; i++)
			blend_px(x + g->left + i, y - g->top + j, c, g->bits[j * g->w + i]);
}

/* ---------- the start screen ---------- */

/* A projector's light that falls to the left (beam.c), and in it what the
 * program is doing. How far the light reaches is how far that is. All of it is
 * in pixels. The text is part of both pictures that the light is mixed of, so
 * that nothing but the mixing is left to do for a picture on the screen. */
#define START_W OVERLAY_START_WIDTH
#define START_H OVERLAY_START_HEIGHT

static const struct beam start_beam = {
	.width = START_W, .height = START_H, .scale = 1, .x = 1585, .y = 470, .slope = 0.3153f, .reach = 900, .gain = 2,
	.glow = 1, .streak = 1, .top = 0x07060C, .bottom = 0x07060C,
	.colours = { 0xFFFFFF, 0xE3D4FF, 0x9572FF, 0x5B3DF0, 0x2A1FA8 }, .colour_at = { 0, 0.1f, 0.33f, 0.65f, 1 },
	.colour_length = 620,
};
static const uint32_t START_TITLE = RGB(0xFF, 0xFF, 0xFF), START_TEXT = RGB(0xF3, 0xEE, 0xFF), START_MORE = RGB(0xD5, 0xCC, 0xF2),
		      START_FOOT = RGB(0xA7, 0x9F, 0xC4), START_SIGN = RGB(0x12, 0x0C, 0x26);

/* Where the text is that changes, and the two pictures without it. */
enum { START_X = 132, SAY_X = 120, SAY_Y = 540, SAY_W = 1000, SAY_H = 440 };
static uint32_t *start_dark, *start_lit, *start_bare[2];

/* Jost (data.S): the title's weight and the other one. */
enum { MEDIUM, REGULAR };
static FT_Face start_font(int weight)
{
	extern const unsigned char start_medium[], start_medium_end[], start_regular[], start_regular_end[];
	static FT_Face faces[2];

	if (!faces[weight] && !start_freetype())
		FT_New_Memory_Face(ft, weight == MEDIUM ? start_medium : start_regular,
				   weight == MEDIUM ? start_medium_end - start_medium : start_regular_end - start_regular, 0,
				   &faces[weight]);
	return faces[weight];
}

/* A line of text from x on, y being its baseline, with so much more space after
 * each letter; or only how wide it is (draw 0). */
static float start_write(int draw, float x, int y, int weight, int size, int space, uint32_t c, const char *s)
{
	FT_Face from = start_font(weight);
	const float left = x;
	FT_UInt last = 0;

	while (from && *s) {
		uint32_t cp = next_cp(&s);
		FT_UInt index = FT_Get_Char_Index(from, cp);
		FT_Vector kerning = { 0 };
		struct glyph *g;
		int at;

		FT_Set_Pixel_Sizes(from, 0, size);
		if (last)
			FT_Get_Kerning(from, last, index, FT_KERNING_UNFITTED, &kerning);
		last = index;
		x += kerning.x / 64.0f;
		at = (int)(x * 4 + 0.5f);
		g = glyph(from, cp, size, at & 3);
		if (!g)
			continue;
		if (draw)
			draw_glyph(g, at >> 2, y, c);
		x += g->adv / 64.0f + space;
	}
	return x - left;
}

/* As many words of s as fit into width, but one at least, into line. Returns
 * what follows them; a \n ends a line too. */
static const char *take_line(const char *s, int size, int width, char line[static 256])
{
	size_t len = 0;

	for (size_t n = 0; n < 255; n++) {
		if (s[n] && s[n] != ' ' && s[n] != '\n')
			continue;
		memcpy(line, s, n);
		line[n] = 0;
		if (len && start_write(0, 0, 0, REGULAR, size, 0, 0, line) > width)
			break;
		len = n;
		if (s[n] != ' ')
			break;
	}
	line[len] = 0;
	return s + len + (s[len] != 0);
}

static int count_lines(const char *s, int size, int width)
{
	char line[256];
	int n = 0;

	for (; *s; n++)
		s = take_line(s, size, width, line);
	return n;
}

/* s in as few lines as fit into width, and these about equally long. y is the
 * first one's baseline; returns the last one's. */
static int text_lines(int y, int size, int height, int width, uint32_t c, const char *s)
{
	int lines = count_lines(s, size, width);
	char line[256];

	while (lines > 1 && count_lines(s, size, width - 10) == lines)
		width -= 10;
	for (int i = 0; i < lines; i++) {
		s = take_line(s, size, width, line);
		start_write(1, START_X, y + i * height, REGULAR, size, 0, c, line);
	}
	return y + (lines - 1) * height;
}

/* The controller's buttons and what they do: a line "A Try again" each. */
static void start_buttons(int y, const char *buttons)
{
	enum { SIZE = 33, ROUND = 42, GAP = 16, BETWEEN = 56 };
	int x = START_X;

	for (const char *s = buttons; *s;) {
		char line[256], sign[2] = { 0 };

		s = take_line(s, SIZE, START_W, line);
		circle(x + ROUND / 2, y - 11, ROUND / 2, START_TEXT);
		if (line[0] == '+') {
			rrect(x + ROUND / 2 - 10, y - 13, 20, 4, 0, START_SIGN);
			rrect(x + ROUND / 2 - 2, y - 21, 4, 20, 0, START_SIGN);
		} else {
			sign[0] = line[0];
			start_write(1, x + (ROUND - start_write(0, 0, 0, MEDIUM, 29, 0, 0, sign)) / 2, y - 1, MEDIUM, 29, 0, START_SIGN,
				    sign);
		}
		x += ROUND + GAP;
		x += start_write(1, x, y, REGULAR, SIZE, 0, START_TEXT, line + 2) + BETWEEN;
	}
}

int overlay_start_open(void)
{
	start_dark = malloc(START_W * START_H * 4);
	start_lit = malloc(START_W * START_H * 4);
	start_bare[0] = malloc(SAY_W * SAY_H * 4);
	start_bare[1] = malloc(SAY_W * SAY_H * 4);
	return start_dark && start_lit && start_bare[0] && start_bare[1] ? 0 : -1;
}

void overlay_start_close(void)
{
	free(start_dark);
	free(start_lit);
	free(start_bare[0]);
	free(start_bare[1]);
	start_dark = start_lit = start_bare[0] = start_bare[1] = NULL;
}

void overlay_start_say(const char *what, const char *buttons)
{
	static int drawn;
	const char *more = strstr(what, "\n\n");
	char first[256];

	snprintf(first, sizeof(first), "%.*s", more ? (int)(more - what) : 255, what);
	pw = START_W;
	ph = START_H;
	for (int lit = 0; lit < 2; lit++) {
		int y = 622;

		pixels = lit ? start_lit : start_dark;
		if (!drawn) {
			beam_draw(&start_beam, pixels, START_W, lit);
			start_write(1, START_X - 5, 511, MEDIUM, 116, 26, START_TITLE, "STREMIO");
			start_write(1, START_X, START_H - 62, REGULAR, 26, 0, START_FOOT,
				    "An unofficial port, not made or supported by Stremio");
		}
		for (int i = 0; i < SAY_H; i++) {
			uint32_t *row = pixels + (SAY_Y + i) * START_W + SAY_X, *bare = start_bare[lit] + i * SAY_W;

			memcpy(drawn ? row : bare, drawn ? bare : row, SAY_W * 4);
		}
		y = text_lines(y, 42, 54, 940, START_TEXT, first);
		if (more)
			y = text_lines(y + 58, 32, 44, 760, START_MORE, more + 2);
		if (buttons)
			start_buttons(y + 92, buttons);
	}
	drawn = 1;
}

/* How bright the beam is to be so many pixels from the lens. */
static float light_at(float far, long done, float seconds)
{
	const float all = start_beam.x;
	/* A wave of light runs along the beam every three seconds. */
	float wave = (far - (fmodf(seconds, 3) / 3 * (all + 1100) - 550)) / 270;
	float light;

	wave = expf(-wave * wave);
	if (done >= 0)
		light = (0.8f + 0.2f * wave) * (1 - smooth(-280, 0, far - done / 100.0f * (all + 280)) * 0.94f);
	else if (done == OVERLAY_START_WAITS)
		light = 0.55f + 0.35f * expf(-far / 400);
	else
		light = 0.36f + 0.44f * expf(-far / 400) + 0.64f * wave;
	/* It leaves the lens when the screen opens. */
	return fminf(1, light) * (1 - smooth(-600, 0, far - smooth(0.1f, 1.3f, seconds) * (all + 600)));
}

void overlay_start_draw(uint32_t *picture, int stride, float seconds, long done, int brightness, int whole)
{
	static float now[START_W / 4];
	uint16_t light[START_W / 4];

	/* Whatever changes, the light gets there within a moment. */
	for (int i = 0; i < START_W / 4; i++) {
		now[i] += (light_at(fabsf(start_beam.x - i * 4), done, seconds) - now[i]) / 8;
		light[i] = now[i] * 256 + 0.5f;
	}
	for (int y = 0; y < START_H; y++)
		beam_mix(picture + y * stride, start_dark + y * START_W, start_lit + y * START_W, light, brightness,
			 whole ? START_W : overlay_start_moves(y), y);
	beam_dust(&start_beam, picture, stride, light, brightness, seconds);
}

int overlay_start_moves(int y)
{
	return beam_end(&start_beam, y);
}
