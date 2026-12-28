/*
 * beam - a projector's beam of light: what the start screen and the program's
 * icon are drawn with.
 *
 * It is worked out once, into two pictures (the lens alone, and the beam as
 * bright as it gets), and every picture on the screen is a mix of the two that
 * is different from column to column. That is cheap enough for 60 of them a
 * second on the processor, with no need for the GPU, which starts later.
 */
#include <math.h>
#include <string.h>
#include "beam.h"

#define RADII 2400     /* the tables by the distance from the lens, in dots of 1080p */
#define ANGLES 4096    /* the rays, from the beam's lower edge to its upper one */
#define TONES 4096     /* from light to what the screen shows, up to TONE_MAX */
#define TONE_MAX 4.0f
#define HALO 70.0f     /* dots that the beam's light spills over its edges, */
#define HALO_END 180.0f   /* and where none of it is left */
#define OCTAVES 4      /* the haze that the light falls through */
#define HAZE_CELL 260.0f
#define HAZE_MAX 72    /* cells of the finest one that a row may have */
#define GRAINS 65536

struct colour { float r, g, b; };

struct tables {
	struct colour light[RADII + 2], glow[RADII + 2];
	float rays[ANGLES + 2], tone[TONES + 2];
	float haze[HAZE_MAX][HAZE_MAX];
	float across[OCTAVES][HAZE_MAX];
	float grain[GRAINS];
};

/* The same numbers each time. */
static uint32_t next_random(uint32_t *state)
{
	*state ^= *state << 13;
	*state ^= *state >> 17;
	*state ^= *state << 5;
	return *state;
}

static float random_part(uint32_t *state)
{
	return (next_random(state) >> 8) / 16777216.0f;
}

static struct colour from_hex(uint32_t c)
{
	return (struct colour){ (c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f };
}

static struct colour between(struct colour a, struct colour b, float k)
{
	return (struct colour){ a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k };
}

static void make_tables(struct tables *t, const struct beam *b)
{
	static const struct { int waves; float height; } octaves[] = { { 14, 1 }, { 40, 0.7f }, { 120, 0.5f }, { 400, 0.25f } };
	const struct colour inner = { 2.8f, 2.7f, 3 }, middle = from_hex(0xA586FF), outer = from_hex(0x4A2FD8);
	uint32_t state = 3;

	memset(t->rays, 0, sizeof(t->rays));
	for (int i = 0; i <= RADII + 1; i++) {
		float at = 1 - expf(-i / b->colour_length), fade = expf(-i * b->scale / b->reach) * b->gain;
		float near = expf(-i / 24.0f) * b->glow, mid = expf(-i / 120.0f) * 0.5f * b->glow, far = expf(-i / 420.0f) * 0.22f * b->glow;
		int c = 0;

		while (c < 3 && at > b->colour_at[c + 1])
			c++;
		t->light[i] = between(from_hex(b->colours[c]), from_hex(b->colours[c + 1]),
				      fminf(1, (at - b->colour_at[c]) / (b->colour_at[c + 1] - b->colour_at[c])));
		t->light[i].r *= fade;
		t->light[i].g *= fade;
		t->light[i].b *= fade;
		t->glow[i].r = inner.r * near + middle.r * mid + outer.r * far;
		t->glow[i].g = inner.g * near + middle.g * mid + outer.g * far;
		t->glow[i].b = inner.b * near + middle.b * mid + outer.b * far;
	}
	for (int o = 0; o < 4; o++) {
		float a = random_part(&state), c = random_part(&state);
		int last = 0;

		for (int i = 0; i <= ANGLES + 1; i++) {
			float at = (float)i / ANGLES * octaves[o].waves;

			if ((int)at > last) {
				last = (int)at;
				a = c;
				c = random_part(&state);
			}
			t->rays[i] += (a + (c - a) * smooth(0, 1, at - last)) * octaves[o].height / 2.45f;
		}
	}
	for (int i = 0; i <= TONES + 1; i++)
		t->tone[i] = 255 * (1 - expf(-1.25f * TONE_MAX * i / TONES));
	for (int y = 0; y < HAZE_MAX; y++)
		for (int x = 0; x < HAZE_MAX; x++)
			t->haze[y][x] = random_part(&state);
	/* Noise of about two steps: dark gradients would be seen as bands without
	 * it. The half is for rounding; nothing gets below 0. */
	for (int i = 0; i < GRAINS; i++)
		t->grain[i] = (random_part(&state) - random_part(&state)) * 2.2f + 0.5f;
}

/* A row's haze: between the rows of cells above and below it. */
static void haze_row(struct tables *t, float y)
{
	float cell = HAZE_CELL;

	for (int o = 0; o < OCTAVES; o++, cell /= 2) {
		int at = (int)(y / cell);
		const float *above = t->haze[(at + o * 11) % HAZE_MAX], *below = t->haze[(at + 1 + o * 11) % HAZE_MAX];
		float k = smooth(0, 1, y / cell - at);

		for (int i = 0; i < HAZE_MAX; i++)
			t->across[o][i] = above[i] + (below[i] - above[i]) * k;
	}
}

static inline float haze_at(const struct tables *t, float x)
{
	float sum = 0, part = 1 / 1.875f, cells = 1 / HAZE_CELL;

	for (int o = 0; o < OCTAVES; o++, part /= 2, cells *= 2) {
		int at = (int)(x * cells);
		float k = x * cells - at;

		k = k * k * (3 - 2 * k);
		sum += part * (t->across[o][at % HAZE_MAX] + (t->across[o][(at + 1) % HAZE_MAX] - t->across[o][at % HAZE_MAX]) * k);
	}
	return sum;
}

int beam_end(const struct beam *b, int y)
{
	float over = fabsf(y + 0.5f - b->y) - HALO_END * b->scale * sqrtf(1 + b->slope * b->slope);

	int end = (int)(b->x - fmaxf(over, 0) / b->slope + 15) & ~15;

	return end < 0 ? 0 : end;
}

/* What a point of the picture shows, 0 to 255 for each colour. haze_row() has
 * been called for its row. */
static struct colour shade(const struct beam *b, const struct tables *t, struct colour a, float x, float y, int lit)
{
	const struct colour thin = from_hex(0xCBB8FF), wide = from_hex(0x6A4BFF);
	const float dx = (b->x - x) / b->scale, dy = (y - b->y) / b->scale, ady = fabsf(dy);
	const float r = fminf(sqrtf(dx * dx + dy * dy), RADII), along = fabsf(dx);
	const int at = (int)r;
	const float vignette = (1 - 0.25f * smooth(700, 1200, hypotf(x - b->width / 2.0f, y - b->height / 2.0f) / b->scale)) * (TONES / TONE_MAX);
	const struct colour glow = between(t->glow[at], t->glow[at + 1], r - at);

	a.r += glow.r;
	a.g += glow.g;
	a.b += glow.b;
	if (ady < 90) {
		float near = expf(-ady / 2.2f - along / 230) * 0.9f * b->streak, far = expf(-ady / 14 - along / 330) * 0.35f * b->streak;

		a.r += thin.r * near + wide.r * far;
		a.g += thin.g * near + wide.g * far;
		a.b += thin.b * near + wide.b * far;
	}
	if (lit) {
		/* How far in from the beam's edge, which is a bit softer the further
		 * away it is. */
		const float half = fmaxf(dx, 0) * b->slope, in = (half - ady) / sqrtf(1 + b->slope * b->slope);
		const float soft = fmaxf(0.8f / b->scale, half * 0.02f);
		const struct colour c = between(t->light[at], t->light[at + 1], r - at);
		/* What spills over: the beam, blurred. */
		float light = 0.24f / (1 + expf(-in * 1.7f / HALO)) * half / (half + HALO);

		if (in > -soft && half > 0) {
			float u = fmaxf(-1, fminf(1, dy / half)), angle = (u + 1) / 2 * ANGLES;
			int ray = (int)angle;
			float rays = t->rays[ray] + (t->rays[ray + 1] - t->rays[ray]) * (angle - ray);

			/* Close to the lens the rays are finer than the pixels. */
			rays = 0.5f + (rays - 0.5f) * fminf(1, r / 260);
			light += smooth(-soft, soft, in) * (0.25f + 1.125f * rays) * (1 - 0.22f * u * u);
		}
		light *= 0.55f + 0.9f * haze_at(t, x / b->scale);
		if (b->end)
			light *= 1 - smooth(b->end - b->end_soft, b->end, dx);
		/* None of it is left where beam_end() says. */
		light *= smooth(-HALO_END, -HALO_END / 2, in);
		a.r += c.r * light;
		a.g += c.g * light;
		a.b += c.b * light;
	}
	a.r = t->tone[(int)fminf(a.r * vignette, TONES)];
	a.g = t->tone[(int)fminf(a.g * vignette, TONES)];
	a.b = t->tone[(int)fminf(a.b * vignette, TONES)];
	return a;
}

void beam_draw(const struct beam *b, uint32_t *picture, int stride, int lit)
{
	/* The light changes little from left to right: every fourth point is
	 * worked out, and the pixels are between two of them. */
	enum { STEP = 4 };
	const struct colour top = from_hex(b->top), bottom = from_hex(b->bottom);
	static struct tables tables, *const t = &tables;
	uint32_t state = 5;

	make_tables(t, b);
	for (int y = 0; y < b->height; y++) {
		const struct colour back = between(top, bottom, (y + 0.5f) / b->height);
		/* The same for both pictures. */
		const int end = lit ? beam_end(b, y) : 0;
		const float *grain = t->grain + next_random(&state) % (GRAINS - 3 * b->width);
		struct colour next;
		haze_row(t, y / b->scale);
		next = shade(b, t, back, 0.5f, y + 0.5f, end > 0);
		for (int x = 0; x < b->width; x += STEP) {
			const struct colour c = next;

			next = shade(b, t, back, x + STEP + 0.5f, y + 0.5f, x + STEP < end);
			for (int i = 0; i < STEP; i++, grain += 3) {
				const struct colour at = between(c, next, (float)i / STEP);
				const int red = at.r + grain[0], green = at.g + grain[1], blue = at.b + grain[2];

				picture[y * stride + x + i] = 0xFF000000u | (uint32_t)(blue > 255 ? 255 : blue) << 16 |
							      (uint32_t)(green > 255 ? 255 : green) << 8 | (uint32_t)(red > 255 ? 255 : red);
			}
		}
	}
}

typedef uint8_t bytes __attribute__((vector_size(16)));
typedef uint8_t half_bytes __attribute__((vector_size(8)));
typedef uint16_t words __attribute__((vector_size(16)));

void beam_mix(uint32_t *out, const uint32_t *dark, const uint32_t *lit, const uint16_t *light, int brightness, int n, int y)
{
	/* Rounded up and down in turns, or there would be bands: the two pictures
	 * have the same noise. */
	static const uint8_t turns[8] = { 16, 176, 80, 240, 208, 48, 144, 112 };
	const half_bytes opaque = { 0, 0, 0, 255, 0, 0, 0, 255 };
	words up;

	for (int i = 0; i < 8; i++)
		up[i] = turns[(i / 4 * 3 + i % 4 * 5 + y * 3) & 7];
	for (int i = 0; i < n; i += 4) {
		const uint16_t of_lit = light[i / 4] * brightness >> 8, of_dark = brightness - of_lit;

		for (int half = 0; half < 4; half += 2) {
			half_bytes a, b;
			words sum;

			memcpy(&a, dark + i + half, 8);
			memcpy(&b, lit + i + half, 8);
			sum = __builtin_convertvector(a, words) * of_dark + __builtin_convertvector(b, words) * of_lit + (half ? 255 - up : up);
			a = __builtin_convertvector(sum >> 8, half_bytes) | opaque;
			memcpy(out + i + half, &a, 8);
		}
	}
}

void beam_dust(const struct beam *b, uint32_t *picture, int stride, const uint16_t *light, int brightness, float seconds)
{
	enum { MOTES = 150 };
	uint32_t state = 99;

	for (int i = 0; i < MOTES; i++) {
		/* Each has a place of its own, and drifts from there. Whoever leaves
		 * the beam comes in again on its other side. */
		const float far = random_part(&state), high = random_part(&state), size = random_part(&state);
		const float speed = random_part(&state) - 0.35f, phase = random_part(&state) * 6.2832f, rise = random_part(&state) - 0.5f;
		float along = far + seconds * speed * 0.012f, u = high + seconds * rise * 0.02f, x, y, shine, radius;

		along -= floorf(along);
		u = (u - floorf(u)) * 2 - 1;
		along = 0.06f + along * 0.94f;
		x = b->x - along * b->x + sinf(seconds * 0.31f + phase) * 7 * b->scale;
		y = b->y + (b->x - x) * b->slope * u + cosf(seconds * 0.23f + phase * 2) * 6 * b->scale;
		radius = (0.8f + size * size * size * 1.7f) * b->scale;
		if (x < 8 || x >= b->width - 8 || y < 8 || y >= b->height - 8)
			continue;
		/* Lit as the beam is there; less at its edges, where they turn round,
		 * and a big one is out of focus. It turns, too. */
		shine = light[(int)x / 4] / 256.0f * 1.5f * brightness * (1 - u * u * u * u) * smooth(0.06f, 0.14f, along) * (1 - smooth(0.9f, 1, along)) *
			expf(-(b->x - x) / b->scale / 1000) * (0.55f + 0.45f * sinf(seconds * (0.5f + size) + phase * 3)) *
			(1 - 0.72f * size * size);
		for (int py = (int)(y - radius - 1); py <= (int)(y + radius + 1); py++)
			for (int px = (int)(x - radius - 1); px <= (int)(x + radius + 1); px++) {
				float d = hypotf(px + 0.5f - x, py + 0.5f - y), a = fmaxf(0, fminf(1, (radius + 0.5f - d))) * shine;
				uint32_t *at = &picture[py * stride + px], r = (*at & 255) + a * 0.85f, g = (*at >> 8 & 255) + a * 0.8f,
					 blue = (*at >> 16 & 255) + a;

				*at = 0xFF000000u | (blue > 255 ? 255 : blue) << 16 | (g > 255 ? 255 : g) << 8 | (r > 255 ? 255 : r);
			}
	}
}
