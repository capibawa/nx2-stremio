/*
 * vulkan - the screen's Vulkan for programs of the guest: what they draw with
 * it is the windows' pictures. See vulkan.c.
 */
#ifndef GX_VULKAN_H
#define GX_VULKAN_H

#include <stdint.h>

/* The host's device, for all: made at the first call, by any thread. NULL if
 * there is none. Its queue is only used between draw.h's queue_lock() and
 * queue_unlock(). (These are VkInstance and so on, for files without Vulkan's
 * headers.) */
struct vulkan {
	struct VkInstance_T *instance;
	struct VkPhysicalDevice_T *gpu;
	struct VkDevice_T *device;
	struct VkQueue_T *queue;        /* of the family 0 */
	int two_sources;                /* the device was made with dualSrcBlend */
};
const struct vulkan *host_vulkan(void);

/* The guest's functions (guest/vulkan.c), by name, for host_symbol(). */
void *vulkan_symbol(const char *name);

/* For wl.c. A surface is committed: 1 if there is another picture for it. */
int vulkan_commit(uint32_t surface);
/* Puts the last pictures of these together, the later ones on top, as the
 * window's (draw_layers()). 0, or -1 if there is none yet. */
struct vulkan_place { uint32_t surface; int x, y; };
int vulkan_window(const struct vulkan_place *places, int count, int width, int height);
/* The program is about to be closed, and not because it failed. */
void vulkan_leave(void);
/* How large the last picture of a surface is: 0 if there is none. */
int vulkan_size(uint32_t surface, int *width, int *height);

#endif
