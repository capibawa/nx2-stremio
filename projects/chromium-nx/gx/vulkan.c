/*
 * vulkan.c - the screen's Vulkan for programs of the guest (guest/vulkan.c).
 *
 * Guest and host share their memory, so nearly all functions are the driver's
 * own. The program has the same device and queue as the screen, which is why a
 * picture goes from one to the other without a copy: what is submitted later
 * waits for what was before it. Here is what has to be different: there is one
 * device, with few extensions, whose queue has several users; and the windows
 * and their pictures, of which the driver knows nothing.
 *
 * A picture is `taken` while the program draws it, then `coming` until its
 * surface is committed, then `shown` until the next one is.
 */
#include <stdlib.h>
#include <string.h>
#include "gx.h"
#include "draw.h"
#include "vulkan.h"
#include "vulkan_functions.h"

#define IMAGES 4
#define MAX_SURFACES 32
#define FORMAT VK_FORMAT_B8G8R8A8_UNORM
#define TRIAL "menus"
#define TRIED 60        /* pictures, after which it is taken to work */

struct window { void *display, *surface; };   /* guest/vulkan.c's */

struct image {
	VkImage image;
	VkImageView view;
	VkDeviceMemory memory;
	VkCommandBuffer to_show, to_draw;
	int taken, drawn;
	struct chain *chain;
};
struct chain {
	struct chain *next;     /* of its surface */
	struct surface *of;
	int width, height, ended;
	struct image images[IMAGES];
};
static struct surface {
	uint32_t number;        /* 0: free */
	struct window window;
	struct chain *chains;
	struct image *coming, *shown;
} surfaces[MAX_SURFACES];

static struct host_lock *lock;          /* all of these */
static struct host_cond *changed;
static const struct vulkan *v;
static VkCommandPool pool;
static int pictures;

static void take_lock(void) { host_lock_acquire(host_lock_once(&lock)); }
static void leave_lock(void) { host_lock_release(lock); }

/* ---------- the device ---------- */

static VkResult create_instance(const VkInstanceCreateInfo *info, const VkAllocationCallbacks *with, VkInstance *made)
{
	const struct vulkan *has = host_vulkan();

	take_lock();
	v = has;
	if (v && !changed) {
		changed = host_cond_new();
		vkCreateCommandPool(v->device, &(VkCommandPoolCreateInfo){ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }, NULL, &pool);
	}
	leave_lock();
	*made = v ? v->instance : VK_NULL_HANDLE;
	return v && pool ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
}
static void destroy_instance(VkInstance instance, const VkAllocationCallbacks *with) { }

static VkResult create_device(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info, const VkAllocationCallbacks *with, VkDevice *made)
{
	host_trial_begin(TRIAL);
	*made = v->device;
	return VK_SUCCESS;
}
static void destroy_device(VkDevice device, const VkAllocationCallbacks *with) { }

static VkResult devices(VkInstance instance, uint32_t *count, VkPhysicalDevice *to)
{
	if (to)
		*to = v->gpu;
	*count = 1;
	return VK_SUCCESS;
}

/* No layers, and no extensions but those that GTK takes for granted. */
static VkResult instance_layers(uint32_t *count, VkLayerProperties *to) { return *count = 0, VK_SUCCESS; }
static VkResult instance_extensions(const char *layer, uint32_t *count, VkExtensionProperties *to) { return *count = 0, VK_SUCCESS; }
static VkResult device_extensions(VkPhysicalDevice gpu, const char *layer, uint32_t *count, VkExtensionProperties *to) { return *count = 0, VK_SUCCESS; }
static PFN_vkVoidFunction no_function(void *of, const char *name) { return NULL; }
static void no_shared_semaphores(VkPhysicalDevice gpu, const VkPhysicalDeviceExternalSemaphoreInfo *info, VkExternalSemaphoreProperties *to) { }

/* What the device was made with, of what GTK asks for. */
static void features(VkPhysicalDevice gpu, VkPhysicalDeviceFeatures2 *to)
{
	to->features = (VkPhysicalDeviceFeatures){ .dualSrcBlend = v->two_sources };
	for (VkBaseOutStructure *next = to->pNext; next; next = next->pNext)
		if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
			((VkPhysicalDeviceVulkan12Features *)next)->timelineSemaphore = 0;
		else if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES)
			((VkPhysicalDeviceSamplerYcbcrConversionFeatures *)next)->samplerYcbcrConversion = 0;
}

static VkResult queue_submit(VkQueue queue, uint32_t count, const VkSubmitInfo *infos, VkFence fence)
{
	VkResult result;

	queue_lock();
	result = vkQueueSubmit(queue, count, infos, fence);
	queue_unlock();
	return result;
}

/* What programs waited for since the log last said it: a free picture, the GPU. */
static uint64_t for_picture, for_gpu, said;
static int pictures_since;

static VkResult wait_for_fences(VkDevice device, uint32_t count, const VkFence *fences, VkBool32 all, uint64_t most)
{
	uint64_t start = host_now_ns();
	VkResult result = vkWaitForFences(device, count, fences, all, most);

	__atomic_add_fetch(&for_gpu, host_now_ns() - start, __ATOMIC_RELAXED);
	return result;
}

static void say_waits(void) /* locked, at each picture */
{
	uint64_t now = host_now_ns();

	pictures_since++;
	if (now - said < 5000000000ULL)
		return;
	if (said)
		host_log("gx: vulkan: %d pictures in %lu ms, each waited %lu us for the last ones and %lu us for the GPU\n", pictures_since,
			 (unsigned long)((now - said) / 1000000), (unsigned long)(for_picture / pictures_since / 1000),
			 (unsigned long)(__atomic_exchange_n(&for_gpu, 0, __ATOMIC_RELAXED) / pictures_since / 1000));
	said = now;
	for_picture = pictures_since = 0;
}

static VkResult wait_idle(VkDevice device)
{
	VkResult result;

	queue_lock();
	result = vkDeviceWaitIdle(device);
	queue_unlock();
	return result;
}

/* ---------- the pictures of a window ---------- */

/* What a program has to hand over a picture with, and get it back. */
static void record(VkCommandBuffer to, VkImage image, VkImageLayout from, VkImageLayout into)
{
	vkBeginCommandBuffer(to, &(VkCommandBufferBeginInfo){
		VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT });
	vkCmdPipelineBarrier(to, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1,
		&(VkImageMemoryBarrier){
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .oldLayout = from, .newLayout = into,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } });
	vkEndCommandBuffer(to);
}

static VkResult image_new(struct image *i, struct chain *chain, VkImageUsageFlags use)
{
	const VkImageCreateInfo info = {
		VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = FORMAT,
		.extent = { chain->width, chain->height, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
		.usage = use | VK_IMAGE_USAGE_SAMPLED_BIT,
	};
	VkCommandBuffer both[2];
	VkResult result = vkCreateImage(v->device, &info, NULL, &i->image);

	i->chain = chain;
	if (result)
		return result;
	i->memory = draw_memory(i->image);
	if (!i->memory)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	result = vkBindImageMemory(v->device, i->image, i->memory, 0);
	if (!result)
		result = vkCreateImageView(v->device, &(VkImageViewCreateInfo){
			VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = i->image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = FORMAT,
			.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } }, NULL, &i->view);
	if (!result)
		result = vkAllocateCommandBuffers(v->device, &(VkCommandBufferAllocateInfo){
			VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 2 }, both);
	if (result)
		return result;
	i->to_show = both[0];
	i->to_draw = both[1];
	record(i->to_show, i->image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	record(i->to_draw, i->image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
	return VK_SUCCESS;
}

/* The chains that the program has given up, but for one whose picture is still
 * needed. */
static void clear_away(struct surface *s)
{
	for (struct chain **at = &s->chains, *c; (c = *at);) {
		if (!c->ended || (s->shown && s->shown->chain == c) || (s->coming && s->coming->chain == c)) {
			at = &c->next;
			continue;
		}
		*at = c->next;
		wait_idle(v->device);
		for (struct image *i = c->images; i < c->images + IMAGES; i++) {
			if (i->to_show)
				vkFreeCommandBuffers(v->device, pool, 2, (VkCommandBuffer[]){ i->to_show, i->to_draw });
			vkDestroyImageView(v->device, i->view, NULL);
			vkDestroyImage(v->device, i->image, NULL);
			vkFreeMemory(v->device, i->memory, NULL);
		}
		free(c);
	}
}

static struct surface *surface_of(uint32_t number)
{
	for (struct surface *s = surfaces; number && s < surfaces + MAX_SURFACES; s++)
		if (s->number == number)
			return s;
	return NULL;
}

static VkSurfaceKHR gx_vulkan_surface(uint32_t number, const struct window *window)
{
	struct surface *s = surfaces;

	take_lock();
	while (s < surfaces + MAX_SURFACES && s->number)
		s++;
	if (s < surfaces + MAX_SURFACES)
		*s = (struct surface){ .number = number, .window = *window };
	else
		s = NULL;
	leave_lock();
	return (VkSurfaceKHR)s;
}

static void surface_end(VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks *with)
{
	struct surface *s = (struct surface *)surface;

	if (!s)
		return;
	take_lock();
	s->coming = s->shown = NULL;
	for (struct chain *c = s->chains; c; c = c->next)
		c->ended = 1;
	clear_away(s);
	s->number = 0;
	leave_lock();
}

static VkResult surface_support(VkPhysicalDevice gpu, uint32_t family, VkSurfaceKHR surface, VkBool32 *to) { return *to = 1, VK_SUCCESS; }

static VkResult surface_can(VkPhysicalDevice gpu, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *to)
{
	*to = (VkSurfaceCapabilitiesKHR){
		.minImageCount = IMAGES, .maxImageCount = IMAGES, .currentExtent = { UINT32_MAX, UINT32_MAX }, .minImageExtent = { 1, 1 },
		.maxImageExtent = { 4096, 4096 }, .maxImageArrayLayers = 1, .supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
		.currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, .supportedCompositeAlpha = VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
		.supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
	};
	return VK_SUCCESS;
}

static VkResult surface_formats(VkPhysicalDevice gpu, VkSurfaceKHR surface, uint32_t *count, VkSurfaceFormatKHR *to)
{
	if (to)
		*to = (VkSurfaceFormatKHR){ FORMAT, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
	*count = 1;
	return VK_SUCCESS;
}

static VkResult surface_modes(VkPhysicalDevice gpu, VkSurfaceKHR surface, uint32_t *count, VkPresentModeKHR *to)
{
	if (to)
		*to = VK_PRESENT_MODE_FIFO_KHR;
	*count = 1;
	return VK_SUCCESS;
}

static void chain_end(VkDevice device, VkSwapchainKHR chain, const VkAllocationCallbacks *with)
{
	struct chain *c = (struct chain *)chain;

	if (!c)
		return;
	take_lock();
	c->ended = 1;
	clear_away(c->of);
	leave_lock();
}

static VkResult chain_new(VkDevice device, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *with, VkSwapchainKHR *made)
{
	struct surface *s = (struct surface *)info->surface;
	struct chain *c = calloc(1, sizeof(*c));
	VkResult result = c ? VK_SUCCESS : VK_ERROR_OUT_OF_HOST_MEMORY;

	*made = VK_NULL_HANDLE;
	if (!c)
		return result;
	*c = (struct chain){ .of = s, .width = info->imageExtent.width, .height = info->imageExtent.height };
	take_lock();
	c->next = s->chains;
	s->chains = c;
	for (int i = 0; i < IMAGES && !result; i++)
		result = image_new(&c->images[i], c, info->imageUsage);
	leave_lock();
	if (result) {
		host_log("gx: vulkan: no pictures of %dx%d (%d)\n", c->width, c->height, result);
		chain_end(device, (VkSwapchainKHR)c, NULL);
		return result;
	}
	*made = (VkSwapchainKHR)c;
	return VK_SUCCESS;
}

static VkResult chain_images(VkDevice device, VkSwapchainKHR chain, uint32_t *count, VkImage *to)
{
	for (int i = 0; to && i < IMAGES; i++)
		to[i] = ((struct chain *)chain)->images[i].image;
	*count = IMAGES;
	return VK_SUCCESS;
}

static VkResult chain_next(VkDevice device, VkSwapchainKHR chain, uint64_t wait, VkSemaphore ready, VkFence fence, uint32_t *index)
{
	struct chain *c = (struct chain *)chain;
	struct image *i;
	VkResult result;
	uint64_t start = host_now_ns();

	take_lock();
	for (;;) {
		for (i = c->images; i < c->images + IMAGES && (i->taken || i == c->of->coming || i == c->of->shown); i++)
			;
		if (i < c->images + IMAGES)
			break;
		host_cond_wait(changed, lock, 100000000);
	}
	for_picture += host_now_ns() - start;
	result = queue_submit(v->queue, 1, &(VkSubmitInfo){
		VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = i->drawn, .pCommandBuffers = &i->to_draw,
		.signalSemaphoreCount = ready != VK_NULL_HANDLE, .pSignalSemaphores = &ready }, fence);
	i->taken = !result;
	*index = i - c->images;
	leave_lock();
	return result;
}

/* Returns the window whose surface is to be committed now, or none. */
static struct window gx_vulkan_present(const VkPresentInfoKHR *info)
{
	static const VkPipelineStageFlags all[4] = {
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
	};
	struct chain *c = (struct chain *)info->pSwapchains[0];
	struct image *i = &c->images[info->pImageIndices[0]];
	struct window window = { NULL, NULL };

	take_lock();
	if (info->waitSemaphoreCount <= 4 && !queue_submit(v->queue, 1, &(VkSubmitInfo){
			VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = info->waitSemaphoreCount, .pWaitSemaphores = info->pWaitSemaphores,
			.pWaitDstStageMask = all, .commandBufferCount = 1, .pCommandBuffers = &i->to_show }, VK_NULL_HANDLE)) {
		i->drawn = 1;
		c->of->coming = i;
		window = c->of->window;
	}
	i->taken = 0;
	leave_lock();
	return window;
}

/* ---------- for wl.c ---------- */

int vulkan_commit(uint32_t surface)
{
	struct surface *s;
	int new = 0;

	take_lock();
	s = surface_of(surface);
	if (s && s->coming) {
		s->shown = s->coming;
		s->coming = NULL;
		clear_away(s);
		host_cond_signal(changed);
		new = 1;
		say_waits();
		if (++pictures == TRIED)
			host_trial_end(TRIAL);
	}
	leave_lock();
	return new;
}

/* Closed before so many pictures, but with some: that works too, and the next
 * start is not to do without. */
void vulkan_leave(void)
{
	int shown = __atomic_load_n(&pictures, __ATOMIC_RELAXED);

	if (shown && shown < TRIED)
		host_trial_end(TRIAL);
}

int vulkan_window(const struct vulkan_place *places, int count, int width, int height)
{
	struct draw_layer layers[DRAW_LAYERS];
	int n = 0, result = -1;

	take_lock();
	for (int i = 0; i < count && n < DRAW_LAYERS; i++) {
		const struct surface *s = surface_of(places[i].surface);

		if (s && s->shown)
			layers[n++] = (struct draw_layer){ s->shown->view, places[i].x, places[i].y, s->shown->chain->width, s->shown->chain->height };
	}
	if (n)
		result = draw_layers(layers, n, width, height);
	leave_lock();
	return result;
}

int vulkan_size(uint32_t surface, int *width, int *height)
{
	const struct surface *s;

	take_lock();
	s = surface_of(surface);
	if (s && !s->shown)
		s = NULL;
	if (s) {
		*width = s->shown->chain->width;
		*height = s->shown->chain->height;
	}
	leave_lock();
	return s != NULL;
}

void *vulkan_symbol(const char *name)
{
	static const struct { const char *name; void *function; } ours[] = {
		{ "gx_vulkan_surface", gx_vulkan_surface }, { "gx_vulkan_present", gx_vulkan_present },
		{ "vkCreateInstance", create_instance }, { "vkDestroyInstance", destroy_instance },
		{ "vkCreateDevice", create_device }, { "vkDestroyDevice", destroy_device },
		{ "vkEnumeratePhysicalDevices", devices }, { "vkEnumerateInstanceLayerProperties", instance_layers },
		{ "vkEnumerateInstanceExtensionProperties", instance_extensions }, { "vkEnumerateDeviceExtensionProperties", device_extensions },
		{ "vkGetInstanceProcAddr", no_function }, { "vkGetDeviceProcAddr", no_function },
		{ "vkGetPhysicalDeviceExternalSemaphoreProperties", no_shared_semaphores }, { "vkGetPhysicalDeviceFeatures2", features },
		{ "vkQueueSubmit", queue_submit }, { "vkDeviceWaitIdle", wait_idle }, { "vkWaitForFences", wait_for_fences },
		{ "vkDestroySurfaceKHR", surface_end }, { "vkGetPhysicalDeviceSurfaceSupportKHR", surface_support },
		{ "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", surface_can }, { "vkGetPhysicalDeviceSurfaceFormatsKHR", surface_formats },
		{ "vkGetPhysicalDeviceSurfacePresentModesKHR", surface_modes }, { "vkCreateSwapchainKHR", chain_new },
		{ "vkDestroySwapchainKHR", chain_end }, { "vkGetSwapchainImagesKHR", chain_images }, { "vkAcquireNextImageKHR", chain_next },
#define DRIVERS(function) { #function, function },
		VULKAN_FUNCTIONS(DRIVERS)       /* those above are found first */
	};

	for (size_t i = 0; i < sizeof(ours) / sizeof(ours[0]); i++)
		if (!strcmp(name, ours[i].name))
			return ours[i].function;
	return NULL;
}
