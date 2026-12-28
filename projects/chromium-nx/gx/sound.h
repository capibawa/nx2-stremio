/*
 * Sound streams of two or six channels, added up for an output of two or six.
 * Six are in the order of Android and of the console: front left, front right,
 * centre, low frequencies, back left, back right.
 */
#ifndef GX_SOUND_H
#define GX_SOUND_H

#include <stdint.h>

#define SOUND_CHANNELS 6

static inline void sound_add(int32_t *mix, int to, const int16_t *f, int from)
{
	if (to == from) {
		for (int c = 0; c < to; c++)
			mix[c] += f[c];
	} else if (from == 2) {
		mix[0] += f[0];
		mix[1] += f[1];
	} else {
		/* As Android mixes six down to two: what has no side goes to
		 * both, 3 dB lower, and all of it at half its loudness. */
		int32_t both = (f[2] + f[3]) * 11585;

		mix[0] += ((f[0] + f[4]) * 16384 + both) >> 15;
		mix[1] += ((f[1] + f[5]) * 16384 + both) >> 15;
	}
}

static inline int16_t sound_clip(int32_t sample)
{
	return sample > 32767 ? 32767 : sample < -32768 ? -32768 : (int16_t)sample;
}

#endif
