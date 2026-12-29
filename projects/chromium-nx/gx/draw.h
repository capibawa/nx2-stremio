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

/* The device has one queue, for the screen and for programs (vulkan.c): only
 * who has the lock may use it. */
void queue_lock(void);
void queue_unlock(void);

/* 0, or -1 if it cannot draw: the log says why, here and below. */
int draw_open(VkPhysicalDevice gpu, VkDevice device, uint32_t family, VkQueue queue);

/* The window's pixels, four bytes each and blue first. Of a picture as large as
 * the last only the rows from top to before bottom are taken. */
int draw_window(const uint8_t *pixels, int width, int height, int stride, int top, int bottom);
/* The start screen's, red first. Another thread may draw it than the one whose
 * window comes together in draw_layers() meanwhile. */
int draw_start(const uint32_t *pixels, int width, int height);
void draw_start_end(void);

/* In place of draw_window(): these on top of each other, the later ones over the
 * others, in a window so large. They are images to sample, blue first, with
 * their alpha in their colours; what is submitted later may change them. */
#define DRAW_LAYERS 17
struct draw_layer {
	VkImageView view;
	int x, y, width, height;
};
int draw_layers(const struct draw_layer *layers, int count, int width, int height);
/* The window's pixels, four bytes each, once they are drawn. Slow. */
int draw_read(uint8_t *to);

/* Memory of the GPU for an image, or none. */
VkDeviceMemory draw_memory(VkImage image);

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
	int start;              /* the start screen, not the window */
	const struct picture *film;   /* or NULL */
	float light;            /* how much of it the window has, 0 to 1 */
	int hdr;                /* the image is for HDR: its bits are RGB10A2's */
	float peak, white;      /* the screen's light then, in nits */
};
int draw(const struct draw *d);

#endif
