/*
 * draw - the window and the film behind it, drawn with Vulkan into the
 * pictures of a screen. See draw.c.
 */
#ifndef GX_DRAW_H
#define GX_DRAW_H

#include <vulkan/vulkan.h>
#include "picture.h"

/* For draw_open(): what a device has to be made with. */
extern const VkPhysicalDeviceVulkan13Features draw_needs;

/* 0, or -1 if it cannot draw: the log says why, here and below. The queue is
 * its own from here on, but between two calls. */
int draw_open(VkPhysicalDevice gpu, VkDevice device, uint32_t family, VkQueue queue);

/* The window's pixels, four bytes each and blue first. Of a picture as large as
 * the last only the rows from top to before bottom are taken. */
int draw_window(const uint8_t *pixels, int width, int height, int stride, int top, int bottom);

/* Waits until there is room for another picture, and returns what is to be
 * signalled when the picture to draw into may be drawn into. */
VkSemaphore draw_ready(void);

struct draw {
	VkImage image;          /* RGBA8, all of whose old contents may go */
	VkImageView view;
	int width, height;
	VkSemaphore ready;      /* draw_ready()'s, or none if it is ready */
	VkSemaphore drawn;      /* signalled then; or none */
	VkImageLayout after;    /* what the image is left as */
	const struct picture *film;   /* or NULL */
	float light;            /* how much of it the window has, 0 to 1 */
	int hdr;                /* the image is for HDR: its bits are RGB10A2's */
	float peak, white;      /* the screen's light then, in nits */
};
int draw(const struct draw *d);

#endif
