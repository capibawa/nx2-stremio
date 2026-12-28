/*
 * rgb10 - what the Switch 2's decoder makes of films with 10 bits. See rgb10.c.
 */
#ifndef GX_RGB10_H
#define GX_RGB10_H

#include <stddef.h>
#include <stdint.h>

/* Y, and U and V in turns, with 8 bits, of an image that is `across` tiles
 * wide. Whole tiles are written: row, the length of a row, is a multiple of
 * 16, and an odd height has one row more. */
void rgb10_planes(const uint8_t *image, int across, int width, int height, uint8_t *y, uint8_t *uv, size_t row);

#endif
