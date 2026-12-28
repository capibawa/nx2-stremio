/* A projector's beam of light, for the start screen (overlay.c) and the
 * program's icon (build/console/icon.c). See beam.c. */
#ifndef GX_BEAM_H
#define GX_BEAM_H

#include <math.h>
#include <stdint.h>

/* 0 to 1 while v goes from one to the other, without a corner at either. */
static inline float smooth(float from, float to, float v)
{
	float k = fmaxf(0, fminf(1, (v - from) / (to - from)));

	return k * k * (3 - 2 * k);
}

/* Colours are 0xRRGGBB, places are in pixels. */
struct beam {
	int width, height;
	float scale;             /* pixels to a dot of a 1080p screen: the size of glows and dust */
	float x, y;              /* the lens; the light falls to the left of it */
	float slope;             /* half the beam's height to its length */
	float reach;             /* where the light has faded to a third */
	float end, end_soft;     /* where it stops, and over how much; 0: nowhere */
	float gain;
	float glow;              /* how much of the lens's own light is seen around it */
	float streak;            /* and to its left and right */
	uint32_t top, bottom;    /* the dark behind it */
	uint32_t colours[5];     /* the light's, from the lens to the far end */
	float colour_at[5];      /* in parts of the way there, 0 to 1, and how long that is */
	float colour_length;
};

/* The picture (RGBA in memory, stride pixels to a row), with the beam (lit) or
 * the lens alone. The two are the same from beam_end() on. */
void beam_draw(const struct beam *b, uint32_t *picture, int stride, int lit);

/* How far the beam and its halo reach in row y, in pixels from the left: a
 * multiple of 16. */
int beam_end(const struct beam *b, int y);

/* The first n pixels of row y, a multiple of 4, between dark and lit: light has
 * a number for every four of them, 0 (dark) to 256 (lit), and brightness, 0 to
 * 256, is for all. */
void beam_mix(uint32_t *out, const uint32_t *dark, const uint32_t *lit, const uint16_t *light, int brightness, int n, int y);

/* Dust that floats in the beam, over what beam_mix() made of it. */
void beam_dust(const struct beam *b, uint32_t *picture, int stride, const uint16_t *light, int brightness, float seconds);

#endif
