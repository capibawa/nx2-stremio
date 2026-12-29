/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * libvulkan.so.1: the console's Vulkan for GTK. The functions are the host's
 * (vulkan.c). A window is known there by its number in the Wayland protocol;
 * what is drawn for it is shown when the window's surface is committed.
 */
#define VK_USE_PLATFORM_WAYLAND_KHR
#include <vulkan/vulkan.h>
#include <wayland-client.h>
#include "../vulkan_functions.h"

#define FUNCTIONS(F) VULKAN_FUNCTIONS(F) F(gx_vulkan_surface) F(gx_vulkan_present)
#include "host_functions.h"

struct window { struct wl_display *display; struct wl_surface *surface; };
VkSurfaceKHR gx_vulkan_surface(uint32_t number, const struct window *window);
struct window gx_vulkan_present(const VkPresentInfoKHR *info);

VkResult vkCreateWaylandSurfaceKHR(VkInstance instance, const VkWaylandSurfaceCreateInfoKHR *info, const VkAllocationCallbacks *with, VkSurfaceKHR *made)
{
	const struct window window = { info->display, info->surface };

	*made = gx_vulkan_surface(wl_proxy_get_id((struct wl_proxy *)info->surface), &window);
	return *made ? VK_SUCCESS : VK_ERROR_OUT_OF_HOST_MEMORY;
}

VkResult vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *info)
{
	const struct window window = gx_vulkan_present(info);

	if (!window.surface)
		return VK_ERROR_DEVICE_LOST;
	wl_surface_commit(window.surface);
	wl_display_flush(window.display);
	return VK_SUCCESS;
}

/* GTK has these for a desktop. */
VkResult vkCreateXlibSurfaceKHR(void)
{
	return VK_ERROR_EXTENSION_NOT_PRESENT;
}
