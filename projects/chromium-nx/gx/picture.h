/*
 * picture - a video shown behind the window. See picture.c.
 */
#ifndef GX_PICTURE_H
#define GX_PICTURE_H

#include "gxhost.h"

/* What a Dolby Vision video whose pictures suit no other screen (profile 5)
 * says of one of them. Y, U and V are first bent: from x on (0 to 1, more than
 * 1 for one that is not used) to a + b v + c v^2, or, where `mixed` is set, to a
 * sum over products of all three (MMR), see nx/screen.c. Less `offset` and
 * through the first matrix they are the eye's three colours in PQ, and through
 * the second, as light, the red, green and blue of BT.2020. */
struct dovi {
	float bends[3][8][4];           /* x, a, b, c */
	float mixes[3][6][4];
	float mixed[3];
	float offset[3];
	float to_eye[9], to_bt2020[9];  /* column after column */
};

/* The picture as the host shows it: rows that follow each other, U and V
 * taking turns. uv is y + width * height, width and height are even. */
struct picture {
	struct room *room;      /* where y is. draw() takes it once for each serial and leaves another: then y is no more */
	uint8_t *y;
	int width, height;
	int left, top, right, bottom;   /* as it is when picture_take() is called */
	int turned;             /* shown after so many quarter turns, clockwise */
	struct gx_colours colours;   /* the space is always known */
	int has_dovi;
	struct dovi dovi;       /* instead of the colours */
	unsigned serial;        /* another for every picture */
	uint64_t due;           /* when it is to be given to the screen */
};

/* Room for so many bytes in memory that the GPU reads, as large as it was or
 * larger (*room is NULL at first): where to write them, or NULL. It is slow to
 * read. draw.c has it, and host_posix.c for a PC without Vulkan. */
uint8_t *picture_room(struct room **room, size_t size);

/* Whether there is a place for a video on the screen: a player is open. */
int picture_placed(void);

/* gx_picture_show() and gx_picture_place(), by name, for host_symbol(). */
void *picture_symbol(const char *name);

/* For the host's decoder: a picture that may have more than 8 bits, then in
 * numbers of 16 (strides are in bytes all the same). And `count` numbers of
 * one of its rows, `step` apart, in 8 bits. dovi may be NULL. */
long picture_show(const struct gx_picture *in, int bits, const struct dovi *dovi, int turned);
void picture_row(uint8_t *to, const uint8_t *from, int count, int step, int bits, int row);

/* For the thread that shows the window: when the screen should be given
 * something new, or the same once more (host_now_ns(); UINT64_MAX: neither),
 * and the picture to show (NULL: none), valid until the next call. It is for
 * giving it to the screen right away. */
uint64_t picture_due(void);
const struct picture *picture_take(void);
/* When the guest last gave one (host_now_ns()), 0: never. */
uint64_t picture_time(void);

#endif
