/* icon.c: the console program's icon, 1024x1024, as a PPM file to standard output: the light of the start screen (gx/beam.c), so short and wide that it is a
 * play sign. Not Stremio's logo: its terms allow nobody else to use that. The console rounds the corners itself. */
#include <stdio.h>
#include "beam.h"

enum { SIZE = 1024 };

int main(void)
{
	static const struct beam icon = {
		.width = SIZE, .height = SIZE, .scale = 1.2f, .x = 836, .y = 512, .slope = 0.6f, .reach = 560, .gain = 5, .end = 580, .end_soft = 130,
		.glow = 1, .streak = 0, .top = 0x20184A, .bottom = 0x080512,
		.colours = { 0xFFFFFF, 0xE0D0FF, 0x8058FF, 0x4028FF, 0x2008F0 }, .colour_at = { 0, 0.2f, 0.46f, 0.64f, 1 }, .colour_length = 420,
	};
	static uint32_t picture[SIZE * SIZE];

	beam_draw(&icon, picture, SIZE, 1);
	printf("P6 %d %d 255\n", SIZE, SIZE);
	for (int i = 0; i < SIZE * SIZE; i++)
		fwrite(&picture[i], 1, 3, stdout);
	return fflush(stdout) || ferror(stdout);
}
