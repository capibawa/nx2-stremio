/* The fast code of rgb10.c against its plain code, for sizes with and without whole tiles: any numbers, and nothing written beside the picture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rgb10.h"

void plain_planes(const uint8_t *image, int across, int width, int height, uint8_t *y, uint8_t *uv, size_t row);

int main(void)
{
	static const int sizes[][2] = { { 1920, 1080 }, { 1916, 802 }, { 426, 242 }, { 16, 2 }, { 640, 361 } };
	int wrong = 0;

	for (int s = 0; s < 5; s++) {
		int w = sizes[s][0], h = sizes[s][1], across = (w + 15) / 16, rows = (h + 1) & ~1;
		size_t row = across * 16, size = row * rows * 3 / 2, room = (size_t)across * ((h + 127) / 128) * 8192;
		uint8_t *image = malloc(room), *a = malloc(size + 64), *b = malloc(size + 64);

		for (size_t i = 0; i < room; i++) image[i] = i & 2048 ? rand() >> 8 : rand() & 1 ? 0 : 255;   /* the ends, too */
		memset(a, 1, size + 64); memset(b, 1, size + 64);
		rgb10_planes(image, across, w, h, a, a + row * rows, row);
		plain_planes(image, across, w, h, b, b + row * rows, row);
		if (memcmp(a, b, size + 64) || a[size] != 1) { printf("%dx%d is wrong\n", w, h); wrong = 1; }
		free(image); free(a); free(b);
	}
	return wrong;
}
