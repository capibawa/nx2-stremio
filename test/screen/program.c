/* program: a program that draws its windows with Vulkan as GTK does, against gx/vulkan.c: a window, another over it, a new size, and many pictures while
 * another thread (wl.c's on the console) shows them. Every dot looked at has to have the colour that it was drawn with */
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gx.h"
#include "draw.h"
#include "vulkan.h"
#include "wl.h"

#define W WL_SCREEN_WIDTH
#define H WL_SCREEN_HEIGHT
struct host_lock { pthread_mutex_t m; };
struct host_cond { pthread_cond_t c; };
struct host_lock *host_lock_new(void) { return calloc(1, sizeof(struct host_lock)); }
void host_lock_acquire(struct host_lock *l) { pthread_mutex_lock(&l->m); }
void host_lock_release(struct host_lock *l) { pthread_mutex_unlock(&l->m); }
struct host_cond *host_cond_new(void) { return calloc(1, sizeof(struct host_cond)); }
void host_cond_signal(struct host_cond *c) { pthread_cond_signal(&c->c); }
int host_cond_wait(struct host_cond *c, struct host_lock *l, int64_t ns)
{
	struct timespec until;

	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_nsec += ns;
	until.tv_sec += until.tv_nsec / 1000000000;
	until.tv_nsec %= 1000000000;
	return pthread_cond_timedwait(&c->c, &l->m, &until);
}
uint64_t host_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ULL + t.tv_nsec; }
void host_log(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }
static int trials;
int host_trial_begin(const char *name) { return ++trials; }
void host_trial_end(const char *name) { trials--; }

#define MUST(call) do { int r = (int)(call); if (r) { printf("WRONG: %s: %d\n", #call, r); exit(1); } } while (0)

const struct vulkan *host_vulkan(void)
{
	static struct vulkan it = { .two_sources = 1 };
	uint32_t one = 1;

	MUST(vkCreateInstance(&(VkInstanceCreateInfo){
		VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .enabledLayerCount = 1, .ppEnabledLayerNames = (const char *[]){ "VK_LAYER_KHRONOS_validation" },
		.enabledExtensionCount = 1, .ppEnabledExtensionNames = (const char *[]){ VK_KHR_SURFACE_EXTENSION_NAME },
		.pApplicationInfo = &(VkApplicationInfo){ VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 } }, NULL, &it.instance));
	vkEnumeratePhysicalDevices(it.instance, &one, &it.gpu);
	MUST(vkCreateDevice(it.gpu, &(VkDeviceCreateInfo){
		VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &draw_needs, .pEnabledFeatures = &(VkPhysicalDeviceFeatures){ .dualSrcBlend = 1 },
		.queueCreateInfoCount = 1, .pQueueCreateInfos = &(VkDeviceQueueCreateInfo){
			VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = (float[]){ 1 } },
		.enabledExtensionCount = 1, .ppEnabledExtensionNames = (const char *[]){ VK_KHR_SWAPCHAIN_EXTENSION_NAME } }, NULL, &it.device));
	vkGetDeviceQueue(it.device, 0, 0, &it.queue);
	MUST(draw_open(it.gpu, it.device, 0, it.queue));
	return &it;
}

/* ---------- the program: every function by its name, as guest/vulkan.c has them ---------- */
#define F(name) ((__typeof__(&name))vulkan_symbol(#name))
struct window { void *display, *surface; };
static VkDevice device;
static VkQueue queue;
static VkCommandPool pool;
static VkRenderPass pass;
struct target {
	VkSurfaceKHR surface;
	VkSwapchainKHR chain;
	int width, height, next;
	VkImage images[8];
	VkImageView views[8];
	VkFramebuffer frames[8];
	struct { VkCommandBuffer commands; VkFence done; VkSemaphore ready, drawn; int used; } under_way[3];
};

static void chain_for(struct target *t, int width, int height)
{
	VkSwapchainKHR old = t->chain;
	VkSurfaceCapabilitiesKHR can;
	uint32_t count = 8;

	t->width = width;
	t->height = height;
	MUST(F(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)(NULL, t->surface, &can));
	MUST(F(vkCreateSwapchainKHR)(device, &(VkSwapchainCreateInfoKHR){
		VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = t->surface, .minImageCount = can.minImageCount, .imageFormat = VK_FORMAT_B8G8R8A8_UNORM,
		.imageExtent = { width, height }, .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .oldSwapchain = old }, NULL, &t->chain));
	if (old) {
		F(vkDeviceWaitIdle)(device);
		for (int i = 0; i < 8 && t->views[i]; i++) {
			F(vkDestroyFramebuffer)(device, t->frames[i], NULL);
			F(vkDestroyImageView)(device, t->views[i], NULL);
			t->views[i] = NULL;
		}
		F(vkDestroySwapchainKHR)(device, old, NULL);
	}
	MUST(F(vkGetSwapchainImagesKHR)(device, t->chain, &count, t->images));
	for (uint32_t i = 0; i < count; i++) {
		MUST(F(vkCreateImageView)(device, &(VkImageViewCreateInfo){
			VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = t->images[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_B8G8R8A8_UNORM,
			.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } }, NULL, &t->views[i]));
		MUST(F(vkCreateFramebuffer)(device, &(VkFramebufferCreateInfo){
			VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = pass, .attachmentCount = 1, .pAttachments = &t->views[i], .width = width,
			.height = height, .layers = 1 }, NULL, &t->frames[i]));
	}
}

static struct target *target_new(uint32_t number, int width, int height)
{
	struct target *t = calloc(1, sizeof(*t));

	t->surface = ((VkSurfaceKHR (*)(uint32_t, const struct window *))vulkan_symbol("gx_vulkan_surface"))(number, &(struct window){ t, t });
	for (int i = 0; i < 3; i++) {
		MUST(F(vkAllocateCommandBuffers)(device, &(VkCommandBufferAllocateInfo){
			VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 }, &t->under_way[i].commands));
		MUST(F(vkCreateFence)(device, &(VkFenceCreateInfo){ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }, NULL, &t->under_way[i].done));
		MUST(F(vkCreateSemaphore)(device, &(VkSemaphoreCreateInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }, NULL, &t->under_way[i].ready));
		MUST(F(vkCreateSemaphore)(device, &(VkSemaphoreCreateInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }, NULL, &t->under_way[i].drawn));
	}
	chain_for(t, width, height);
	return t;
}

/* One colour (r, g, b, a of 255), and hands it over. */
static void picture(struct target *t, int r, int g, int b, int a)
{
	__typeof__(t->under_way[0]) *u = &t->under_way[t->next++ % 3];
	const VkPipelineStageFlags at = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
	const VkClearValue colour = { .color.float32 = { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f } };
	struct window window;
	uint32_t i;

	if (u->used++) {
		MUST(F(vkWaitForFences)(device, 1, &u->done, 1, UINT64_MAX));
		MUST(F(vkResetFences)(device, 1, &u->done));
	}
	MUST(F(vkAcquireNextImageKHR)(device, t->chain, UINT64_MAX, u->ready, VK_NULL_HANDLE, &i));
	MUST(F(vkBeginCommandBuffer)(u->commands, &(VkCommandBufferBeginInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }));
	F(vkCmdBeginRenderPass)(u->commands, &(VkRenderPassBeginInfo){
		VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = pass, .framebuffer = t->frames[i], .renderArea.extent = { t->width, t->height },
		.clearValueCount = 1, .pClearValues = &colour }, VK_SUBPASS_CONTENTS_INLINE);
	F(vkCmdEndRenderPass)(u->commands);
	MUST(F(vkEndCommandBuffer)(u->commands));
	MUST(F(vkQueueSubmit)(queue, 1, &(VkSubmitInfo){
		VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &u->ready, .pWaitDstStageMask = &at, .commandBufferCount = 1,
		.pCommandBuffers = &u->commands, .signalSemaphoreCount = 1, .pSignalSemaphores = &u->drawn }, u->done));
	window = ((struct window (*)(const VkPresentInfoKHR *))vulkan_symbol("gx_vulkan_present"))(&(VkPresentInfoKHR){
		VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &u->drawn, .swapchainCount = 1, .pSwapchains = &t->chain,
		.pImageIndices = &i });
	MUST(window.surface != t);
}

/* ---------- what is to be seen ---------- */
static uint8_t *seen;
static int bad;
static void check(const char *what, int x, int y, int r, int g, int b, int a)
{
	const uint8_t *p = seen + ((size_t)y * W + x) * 4;

	if (abs(p[0] - b) > 1 || abs(p[1] - g) > 1 || abs(p[2] - r) > 1 || abs(p[3] - a) > 1) {
		printf("WRONG: %s, at %d, %d: %d %d %d %d and not %d %d %d %d\n", what, x, y, p[2], p[1], p[0], p[3], r, g, b, a);
		bad++;
	}
}
static void look(const struct vulkan_place *places, int count)
{
	MUST(vulkan_window(places, count, W, H));
	MUST(draw_read(seen));
}

static atomic_int stop, shows;
static void *shower(void *arg)
{
	while (!stop) {
		if (vulkan_commit(1)) {
			MUST(vulkan_window(&(struct vulkan_place){ 1, 0, 0 }, 1, W, H));
			shows++;
		}
		nanosleep(&(struct timespec){ .tv_nsec = 500000 }, NULL);
	}
	return NULL;
}

int main(void)
{
	const struct vulkan_place both[] = { { 1, 0, 0 }, { 2, 100, 50 } };
	VkPhysicalDeviceFeatures2 has = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	struct target *window, *menu;
	VkInstance instance;
	VkPhysicalDevice gpu;
	uint32_t count = 0;
	pthread_t thread;
	int w, h;

	seen = malloc((size_t)W * H * 4);
	MUST(F(vkCreateInstance)(NULL, NULL, &instance));
	MUST(F(vkEnumeratePhysicalDevices)(instance, &count, NULL));
	MUST(count != 1 || F(vkEnumeratePhysicalDevices)(instance, &count, &gpu));
	F(vkGetPhysicalDeviceFeatures2)(gpu, &has);
	MUST(!has.features.dualSrcBlend || F(vkCreateDevice)(gpu, NULL, NULL, &device));
	F(vkGetDeviceQueue)(device, 0, 0, &queue);
	MUST(F(vkCreateCommandPool)(device, &(VkCommandPoolCreateInfo){
		VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT }, NULL, &pool));
	MUST(F(vkCreateRenderPass)(device, &(VkRenderPassCreateInfo){
		VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &(VkAttachmentDescription){
			.format = VK_FORMAT_B8G8R8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE, .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR },
		.subpassCount = 1, .pSubpasses = &(VkSubpassDescription){ .colorAttachmentCount = 1,
			.pColorAttachments = &(VkAttachmentReference){ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL } } }, NULL, &pass));

	window = target_new(1, W, H);
	menu = target_new(2, 300, 200);
	MUST(!vulkan_window(both, 2, W, H));                    /* nothing yet */
	picture(window, 200, 100, 50, 255);
	MUST(!vulkan_window(both, 2, W, H) || vulkan_size(1, &w, &h));   /* nor before it is committed */
	MUST(!vulkan_commit(1) || vulkan_commit(1) || vulkan_commit(3));
	picture(menu, 0, 64, 128, 128);                        /* half of it is seen through */
	MUST(!vulkan_commit(2) || !vulkan_size(2, &w, &h) || w != 300 || h != 200);
	look(both, 2);
	check("the window", 10, 10, 200, 100, 50, 255);
	check("just beside the menu", 99, 49, 200, 100, 50, 255);
	check("just after the menu", 400, 250, 200, 100, 50, 255);
	check("the menu's first dot", 100, 50, 100, 114, 153, 255);
	check("the menu's last dot", 399, 249, 100, 114, 153, 255);

	picture(window, 1, 2, 3, 0);                            /* a film would be seen here */
	vulkan_commit(1);
	look(both, 1);
	check("nothing but the window", 200, 100, 1, 2, 3, 0);

	chain_for(menu, 500, 100);                              /* the old one stays until there is a new picture */
	look(both, 2);
	check("the menu before its new size", 399, 249, 0, 65, 129, 128);
	picture(menu, 9, 9, 9, 255);
	vulkan_commit(2);
	look(both, 2);
	check("the menu with its new size", 599, 149, 9, 9, 9, 255);
	check("where it was before", 300, 200, 1, 2, 3, 0);

	F(vkDeviceWaitIdle)(device);
	for (int i = 0; i < 8 && menu->views[i]; i++) {
		F(vkDestroyFramebuffer)(device, menu->frames[i], NULL);
		F(vkDestroyImageView)(device, menu->views[i], NULL);
	}
	F(vkDestroySwapchainKHR)(device, menu->chain, NULL);
	F(vkDestroySurfaceKHR)(instance, menu->surface, NULL);
	look(both, 2);
	check("where the closed menu was", 150, 60, 1, 2, 3, 0);

	pthread_create(&thread, NULL, shower, NULL);
	for (int i = 1; i <= 300; i++) {
		picture(window, i % 256, 255 - i % 256, i / 2, 255);
		if (i % 100 == 0)
			chain_for(window, W, H);
	}
	picture(window, 7, 77, 177, 255);
	nanosleep(&(struct timespec){ .tv_nsec = 300000000 }, NULL);
	stop = 1;
	pthread_join(thread, NULL);
	look(both, 1);
	check("the last of many", 960, 540, 7, 77, 177, 255);
	if (trials) {
		printf("WRONG: the trial did not end\n");
		bad++;
	}
	printf("%s: a program's windows, %d of 301 pictures seen\n", bad ? "WRONG" : "ok", shows);
	return bad > 0;
}
