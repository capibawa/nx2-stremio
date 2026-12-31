/* Changed in December 2026 to run Stremio on the Switch 2. */
/* screen.c - the console's screen, for the pictures that draw.c makes. */
#include <string.h>
#include "nx.h"
#include <stdlib.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_vi.h>
#include "draw.h"
#include "vulkan.h"
#include "pace.h"
#include "picture.h"
#include "update.h"
#include "video.h"
#include "wl.h"

/*
 * The screen, through Vulkan: the start screen's thread has it first (start.c),
 * then the one that calls screen_show(). Nothing of libnx's may draw on it from
 * nx_screen_open() on, nor have it then: the display service takes only one who
 * shows pictures at a time, and refuses the GPU's to the other.
 */
#define IMAGES 8                        /* more than any driver has (OunceVK: 3) */
static VkPhysicalDevice gpu;
static VkDevice device;
static VkQueue queue;
static VkSurfaceKHR surface;
static VkFence let_go;                  /* next_image() */
static struct chain {                   /* the pictures that take turns on the screen */
	VkSwapchainKHR chain;
	VkImage images[IMAGES];
	VkImageView views[IMAGES];
	VkSemaphore drawn[IMAGES];
	u32 count, width, height;
} chain, was_chain;                     /* the last one, until the screen has a picture of the new one */
static enum { NOT_OPEN, AT_START, OPEN, NO_SCREEN } screen;

/*
 * The window has the screen's size, also when that changes (the dock). By
 * itself it has 1280 x 720, which the console stretches. Nothing of ours has
 * drawn pictures as large as a TV of 4K before: should they end the program or
 * be refused, a TV gets 1920 x 1080.
 */
#define LARGE_SCREEN "large-screen"
#define LARGE_PICTURES 30              /* when so many were shown, all is well */

static enum { NO_LARGE_YET, LARGE_ON_TRIAL, LARGE_IS_FINE, NO_LARGE } large_screen;
static Result present_refused;         /* __wrap_vi2PresentLayer() */

static void size_window(void)
{
	NWindow *window = nwindowGetDefault();
	Result rc;

	if (large_screen != NO_LARGE) {
		rc = nwindowSetModeDimensions(window, 1920, 1080, 0, 0);   /* 0: as the TV is given */
		if (R_SUCCEEDED(rc))
			return;
		host_log("gx: screen: the size of a TV's is not known (%#x)\n", rc);
		large_screen = NO_LARGE;
	}
	rc = nwindowSetDimensions(window, 1920, 1080);
	if (R_FAILED(rc))
		host_log("gx: screen: the window stays small (%#x)\n", rc);
}

static u32 shown_width, shown_height;  /* of the window, at the last picture */

static int window_is_new(void)
{
	u32 width = 0, height = 0;

	/* The trial needs its pictures even while the app draws none: closed
	 * before its end, the program would leave a TV at 1080p from then on. */
	if (large_screen == LARGE_ON_TRIAL)
		return 1;
	nwindowGetDimensions(nwindowGetDefault(), &width, &height);
	return width != shown_width || height != shown_height;
}

/* Whether the window has another size from here. */
static int window_changed(void)
{
	static int large_pictures;
	Result refused = __atomic_load_n(&present_refused, __ATOMIC_RELAXED);
	u32 width = 0, height = 0;

	if (large_screen == LARGE_ON_TRIAL && R_FAILED(refused)) {
		host_log("gx: screen: pictures of %ux%u are refused (%#x)\n", shown_width, shown_height, refused);
		large_screen = NO_LARGE;   /* the trial's file stays, for the next start */
		size_window();
	}
	nwindowGetDimensions(nwindowGetDefault(), &width, &height);
	if (large_screen == LARGE_ON_TRIAL && (width <= 1920 || ++large_pictures == LARGE_PICTURES)) {
		host_trial_end(LARGE_SCREEN);
		large_screen = width > 1920 ? LARGE_IS_FINE : NO_LARGE_YET;
	}
	if (width == shown_width && height == shown_height)
		return 0;
	host_log("gx: screen: it has %ux%u\n", width, height);
	if (width > 1920 && large_screen == NO_LARGE_YET) {
		host_trial_begin(LARGE_SCREEN);
		large_screen = LARGE_ON_TRIAL;
		large_pictures = 0;
		__atomic_store_n(&present_refused, 0, __ATOMIC_RELAXED);
	}
	shown_width = width;
	shown_height = height;
	return 1;
}

/*
 * HDR (HDR10's PQ in BT.2020) while a film has it and the screen too. The
 * driver only makes RGBA8 images for the window. RGB10A2 has four
 * bytes as well, so the images are made as those (__wrap_gsvCreateImage()) and
 * the shader writes its bits. That takes new images, and nothing of ours has
 * done it before: should it end the program, the next start does without.
 */
static int screen_hdr;                 /* the window's images are for HDR */
static float hdr_peak, hdr_white;      /* the screen's, in nits; no HDR if hdr_peak is 0 */

#define HDR_SCREEN "hdr-screen"
#define HDR_PICTURES 30                /* when so many were shown, all is well */

static enum { NO_HDR_YET, HDR_ON_TRIAL, HDR_IS_FINE, NO_HDR } hdr_state;
static int hdr_wanted;                 /* of the images made from now on */

Result __real_gsvCreateImage(const GsvImageLayout *layout, u32 memory, u32 *image);
Result __wrap_gsvCreateImage(const GsvImageLayout *layout, u32 memory, u32 *image)
{
	enum { RGB10A2_PQ = 4 };
	int hdr = __atomic_load_n(&hdr_wanted, __ATOMIC_RELAXED);
	GsvImageLayout mine = *layout;
	Result rc = 0;

	if (hdr) {
		mine.pixel_format = RGB10A2_PQ;
		rc = __real_gsvCreateImage(&mine, memory, image);
		if (R_FAILED(rc))
			host_log("gx: screen: no image for HDR (%#x)\n", rc);
	}
	/* Without an image the driver would give up the window for good. */
	if (!hdr || R_FAILED(rc)) {
		hdr = 0;
		rc = __real_gsvCreateImage(layout, memory, image);
	}
	__atomic_store_n(&screen_hdr, hdr, __ATOMIC_RELAXED);
	return rc;
}

/* Which light the screen gives: that can change at any time (the dock). libounce
 * has no calls for these two commands of the display service. */
static void ask_light(void)
{
	enum { HDR_STATUS = 104, HDR_PAPER_WHITE = 105, IS_HDR = 2 };
	struct { u64 format; u16 peak, unknown[3]; } status = { 0 };
	static u64 asked;
	u16 white = 0;
	Vi2Display *display;
	float peak = 0;

	if (asked && host_now_ns() - asked < 1000000000ULL)
		return;
	asked = host_now_ns();
	if (R_SUCCEEDED(nwindowGetVi2Display(nwindowGetDefault(), &display)) &&
	    R_SUCCEEDED(tipcDispatchInOut(vi2GetServiceSession(), HDR_STATUS, display->name, status)) &&
	    R_SUCCEEDED(tipcDispatchInOut(vi2GetServiceSession(), HDR_PAPER_WHITE, display->name, white)) &&
	    status.format == IS_HDR && white && status.peak > white)
		peak = status.peak;
	if (peak != hdr_peak || (peak && white != hdr_white))
		host_log("gx: screen: HDR %s (format %lu), %u nits at most, white %u\n", peak ? "yes" : "no", status.format, status.peak, white);
	hdr_peak = peak;
	hdr_white = white;
}

static int not_shown;                   /* so many pictures; the log says why for the first ones */

static int failed(const char *what, VkResult result)
{
	if (result >= 0)
		return 0;
	if (not_shown < 10)
		host_log("gx: screen: %.*s failed (%d)\n", (int)strcspn(what, "("), what, result);
	return 1;
}
#define FAILED(call) failed(#call, call)

static void wait_idle(void)
{
	queue_lock();
	vkQueueWaitIdle(queue);
	queue_unlock();
}

static void chain_end(struct chain *c)
{
	for (int i = 0; i < IMAGES; i++) {
		vkDestroyImageView(device, c->views[i], NULL);
		vkDestroySemaphore(device, c->drawn[i], NULL);
	}
	vkDestroySwapchainKHR(device, c->chain, NULL);
	memset(c, 0, sizeof(*c));
}

/* New images, of the window's size as it is and for HDR or not. Those of before
 * stay on the screen until the first of the new ones is shown. */
static int new_images(int hdr)
{
	VkSurfaceCapabilitiesKHR can;
	VkSwapchainCreateInfoKHR info = {
		VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = surface, .imageFormat = VK_FORMAT_R8G8B8A8_UNORM,
		.imageExtent = { shown_width, shown_height }, .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
		.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
		.presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = 1, .oldSwapchain = chain.chain,
	};

	__atomic_store_n(&hdr_wanted, hdr, __ATOMIC_RELAXED);
	wait_idle();
	chain_end(&was_chain);
	was_chain = chain;
	memset(&chain, 0, sizeof(chain));
	chain.count = IMAGES;
	if (FAILED(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &can)))
		return -1;
	info.minImageCount = can.minImageCount;
	if (FAILED(vkCreateSwapchainKHR(device, &info, NULL, &chain.chain)) ||
	    failed("so many images", vkGetSwapchainImagesKHR(device, chain.chain, &chain.count, chain.images) ? -1 : 0))
		return -1;
	for (u32 i = 0; i < chain.count; i++) {
		const VkImageViewCreateInfo view = {
			VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = chain.images[i], .viewType = VK_IMAGE_VIEW_TYPE_2D,
			.format = info.imageFormat, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
		};

		if (FAILED(vkCreateImageView(device, &view, NULL, &chain.views[i])) ||
		    FAILED(vkCreateSemaphore(device, &(VkSemaphoreCreateInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }, NULL, &chain.drawn[i])))
			return -1;
	}
	chain.width = shown_width;
	chain.height = shown_height;
	host_log("gx: screen: pictures of %ux%u\n", chain.width, chain.height);
	return 0;
}

/* Before each picture that is shown: the images that it needs. */
static void choose_light(const struct picture *video)
{
	static int pictures;
	int film = video && (video->has_dovi || video->colours.transfer == GX_PQ || video->colours.transfer == GX_HLG);
	Result refused = __atomic_load_n(&present_refused, __ATOMIC_RELAXED);
	int hdr;

	if (!screen_hdr && (hdr_state == NO_HDR || !film))
		return;
	ask_light();
	if (screen_hdr && R_FAILED(refused)) {
		host_log("gx: screen: pictures with HDR are refused (%#x)\n", refused);
		hdr_state = NO_HDR;   /* the trial's file stays, for the next start */
	} else if (hdr_state == HDR_ON_TRIAL && ++pictures == HDR_PICTURES) {
		host_trial_end(HDR_SCREEN);
		hdr_state = HDR_IS_FINE;
	}
	hdr = hdr_state != NO_HDR && hdr_peak && film;
	if (hdr == screen_hdr)
		return;
	if (hdr && hdr_state == NO_HDR_YET) {
		if (!host_trial_begin(HDR_SCREEN)) {
			hdr_state = NO_HDR;
			return;
		}
		hdr_state = HDR_ON_TRIAL;
		pictures = 0;
	}
	if (hdr)
		__atomic_store_n(&present_refused, 0, __ATOMIC_RELAXED);
	if (!hdr && hdr_state == HDR_ON_TRIAL) {   /* a film that ended at once */
		host_trial_end(HDR_SCREEN);
		hdr_state = NO_HDR_YET;
	}
	new_images(hdr);
	if (hdr && !screen_hdr) {
		hdr_state = NO_HDR;
		new_images(0);
	}
	host_log("gx: screen: %s HDR\n", screen_hdr ? "with" : "without");
}

/* The first picture after the start screen comes out of the dark that this
 * one went into. */
#define APPEARS_NS 250000000ULL
static int appears;
static u64 dark_since;

int host_screen_changed(void)
{
	return screen == OPEN && (appears || window_is_new());
}

/* How much of its light a picture gets now. */
static float light_now(void)
{
	static u64 since;
	u64 now = host_now_ns();

	if (!appears)
		return 1;
	if (!since) {
		since = now;
		host_log("gx: screen: dark for %lu ms after the start screen\n", (unsigned long)((now - dark_since) / 1000000));
	}
	appears = now - since < APPEARS_NS;
	return appears ? (float)(now - since) / APPEARS_NS : 1;
}

static int open_device(struct vulkan *to)
{
	const VkInstanceCreateInfo wanted = {
		VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
		.pApplicationInfo = &(VkApplicationInfo){ VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 },
		.enabledExtensionCount = 2,
		.ppEnabledExtensionNames = (const char *[]){ VK_KHR_SURFACE_EXTENSION_NAME, VK_NN_VI_SURFACE_EXTENSION_NAME },
	};
	VkPhysicalDeviceFeatures has, uses = { 0 };
	const VkDeviceCreateInfo with = {
		VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &draw_needs, .pEnabledFeatures = &uses, .queueCreateInfoCount = 1,
		.pQueueCreateInfos = &(VkDeviceQueueCreateInfo){   /* the first family can do all */
			VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = (float[]){ 1 } },
		.enabledExtensionCount = 1, .ppEnabledExtensionNames = (const char *[]){ VK_KHR_SWAPCHAIN_EXTENSION_NAME },
	};
	u32 one = 1;

	if (FAILED(vkCreateInstance(&wanted, NULL, &to->instance)) || FAILED(vkEnumeratePhysicalDevices(to->instance, &one, &to->gpu)))
		return -1;
	vkGetPhysicalDeviceFeatures(to->gpu, &has);
	to->two_sources = uses.dualSrcBlend = has.dualSrcBlend;
	if (FAILED(vkCreateDevice(to->gpu, &with, NULL, &to->device)))
		return -1;
	vkGetDeviceQueue(to->device, 0, 0, &to->queue);
	return draw_open(to->gpu, to->device, 0, to->queue);
}

const struct vulkan *host_vulkan(void)
{
	static struct host_lock *lock;
	static struct vulkan it;
	static int opened;      /* or -1: it cannot be */

	host_lock_acquire(host_lock_once(&lock));
	if (!opened) {
		nx_screen_thread = threadGetCurHandle();
		opened = open_device(&it) ? -1 : 1;
	}
	host_lock_release(lock);
	return opened > 0 ? &it : NULL;
}

/* For the start screen. Not while libnx's console is there. */
int nx_screen_open(void)
{
	const VkViSurfaceCreateInfoNN on = { VK_STRUCTURE_TYPE_VI_SURFACE_CREATE_INFO_NN, .window = nwindowGetDefault() };
	const struct vulkan *v = host_vulkan();

	if (!v || FAILED(vkCreateViSurfaceNN(v->instance, &on, NULL, &surface)) ||
	    FAILED(vkCreateFence(v->device, &(VkFenceCreateInfo){ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }, NULL, &let_go)))
		return -1;
	gpu = v->gpu;
	device = v->device;
	queue = v->queue;
	if (nx_trial_failed(LARGE_SCREEN))
		large_screen = NO_LARGE;
	size_window();
	window_changed();
	screen = AT_START;
	return 0;
}

/* From the start screen, for the window. */
static void take_screen(void)
{
	screen = nx_console_off() ? NO_SCREEN : OPEN;
	appears = 1;
	dark_since = host_now_ns();
	if (screen == OPEN)
		update_watch();
}

/* An image that the screen has let go of. This thread waits for that, not the
 * GPU: it has one queue, where all that the menus draw next would wait too. */
static VkResult next_image(u32 *i)
{
	VkResult result = vkAcquireNextImageKHR(device, chain.chain, UINT64_MAX, VK_NULL_HANDLE, let_go, i);

	if (result >= 0 && !(result = vkWaitForFences(device, 1, &let_go, 1, UINT64_MAX)))
		result = vkResetFences(device, 1, &let_go);
	return result;
}

/* Draws a picture and gives it to the screen: the start screen's, or the
 * window's over a film if there is one. */
static void show(int start, const struct picture *film)
{
	nx_screen_thread = threadGetCurHandle();
	for (int tries = 0; tries < 3; tries++) {
		struct draw d = {
			.after = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .start = start, .film = film, .light = start || film ? 1 : light_now(), .hdr = screen_hdr,
			.peak = hdr_peak, .white = hdr_white,
		};
		VkResult result;
		u32 i;

		if (draw_ready())
			break;
		if ((window_changed() || !chain.chain) && new_images(screen_hdr)) {
			chain_end(&chain);   /* and with nothing of before once more */
			chain_end(&was_chain);
			continue;
		}
		/* The size may change after this: then the next picture has it. */
		result = next_image(&i);
		if (!failed("the next image", result)) {
			d.image = chain.images[i];
			d.view = chain.views[i];
			d.drawn = chain.drawn[i];
			d.width = chain.width;
			d.height = chain.height;
			if (draw(&d)) {      /* the image is given back with all of them */
				wait_idle();
				chain_end(&chain);
				break;
			}
			queue_lock();
			result = vkQueuePresentKHR(queue, &(VkPresentInfoKHR){
					VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &chain.drawn[i],
					.swapchainCount = 1, .pSwapchains = &chain.chain, .pImageIndices = &i });
			queue_unlock();
			if (!failed("vkQueuePresentKHR", result)) {
				if (was_chain.chain) {
					wait_idle();
					chain_end(&was_chain);
				}
				return;
			}
		}
		wait_idle();
		chain_end(&chain);
	}
	if (not_shown++ < 10)
		host_log("gx: screen: a picture is not shown\n");
}

/* The next picture of the start screen, red first. It waits for the screen to
 * take the last one but one, which keeps the pace. How long the pixels took. */
u64 nx_screen_show_start(const u32 *pixels, int width, int height)
{
	u64 start, copying;

	draw_ready();   /* the wait is no work */
	start = host_now_ns();
	draw_start(pixels, width, height);
	copying = host_now_ns() - start;
	show(1, NULL);
	return copying;
}

/* Shows pixels of four bytes, blue first (NULL: those of last time), over a
 * film if there is one; not yet if now is 0. Of a picture as large as the
 * last only the rows from top to before bottom are taken. The time that took,
 * in nanoseconds. */
static u64 screen_show(const u8 *pixels, int width, int height, int stride, int top, int bottom, int now,
		       const struct picture *film)
{
	u64 copying = 0;

	if (screen == AT_START)
		take_screen();
	if (screen != OPEN)
		return 0;
	if (now)   /* else the film comes with the next picture */
		choose_light(film);
	if (pixels) {
		u64 start = host_now_ns();

		draw_window(pixels, width, height, stride, top, bottom);
		copying = host_now_ns() - start;
	}
	if (now)
		show(0, film);
	return copying;
}

/* Whether a picture has one colour only. */
static int is_empty(const uint8_t *pixels, int width, int height, int stride)
{
	for (int y = 0; y < height; y++, pixels += stride)
		if (memcmp(pixels, pixels + 4, (width - 1) * 4) || (y && memcmp(pixels, pixels - stride, 4)))
			return 0;
	return 1;
}

/* The window's picture (wl.c): its pixels as they are. */
uint64_t host_present(const uint8_t *pixels, int width, int height, int stride, int top, int bottom,
		      const struct picture *video, int now)
{
	/* The start screen stays until there is something to see. */
	if (nx_console_on == SCREEN_START && (!pixels || is_empty(pixels, width, height, stride)))
		return 0;
	return screen_show(pixels, width, height, stride, top, bottom, now, video);
}

/* The same, but its picture is what draw_layers() made. */
uint64_t host_present_drawn(int width, int height, const struct picture *video, int now)
{
	if (nx_console_on == SCREEN_START) {
		uint8_t *pixels = malloc((size_t)width * height * 4);
		int empty = !pixels || draw_read(pixels) || is_empty(pixels, width, height, width * 4);

		free(pixels);
		if (empty)
			return 0;
	}
	return screen_show(NULL, 0, 0, 0, 0, 0, now, video);
}

/*
 * When the pictures of a video really come on the screen, for pace.c. The
 * system says when the screen lets go of a picture, which is when the next one
 * takes its place.
 */
static struct {
	Mutex lock;
	CondVar more;
	struct {
		Vi2Dependency before;   /* reached when this one is on the screen */
		u64 given;
	} pictures[8];
	unsigned in, out;
} watched;

static u32 screen_hz;                   /* its pictures per second, at most */

/* Which screen it is: that can change at any time (the dock). */
static void ask_screen(void)
{
	static u32 was_hz;
	static bool was_variable;
	static Result was;
	Vi2DisplayModeCapability can = { 0 };
	Vi2Display *display;
	bool variable = false;
	u32 hz = 0;
	Result rc = nwindowGetVi2Display(nwindowGetDefault(), &display);

	if (R_SUCCEEDED(rc))
		rc = vi2QueryDisplayRefreshRate(display, &hz, &variable);
	if (R_FAILED(rc)) {
		if (rc != was)
			host_log("gx: screen: its pictures per second are not known (%#x)\n", rc);
	} else if (hz != was_hz || variable != was_variable) {
		u32 level = 0;

		pace_screen(hz, variable);
		__atomic_store_n(&screen_hz, hz, __ATOMIC_RELAXED);
		vi2QueryDisplayModeCapability(display, &can);
		vi2QueryDisplayBufferMaxResolution(display, &level);
		host_log("gx: screen: it could do %#lx, %#lx (1: 60, 2: 120, the top bit: at any time), HDR %#lx, pictures of level %u\n",
			 can.refresh_rates, can.refresh_rates_secondary, can.hdr_output_formats, level);
		was_hz = hz;
		was_variable = variable;
	}
	was = rc;
}

static void watch_screen(void *arg)
{
	GsvSync sync;
	Result rc = gsvOpenSync(&sync);
	u64 asked = 0;

	(void)arg;
	if (R_FAILED(rc))
		host_log("gx: screen: when it shows a picture is not known (%#x)\n", rc);
	for (;;) {
		Vi2Dependency before;
		bool shown = false;
		u64 given, start;

		mutexLock(&watched.lock);
		while (watched.in == watched.out)
			condvarWait(&watched.more, &watched.lock);
		before = watched.pictures[watched.out % 8].before;
		given = watched.pictures[watched.out % 8].given;
		watched.out++;
		mutexUnlock(&watched.lock);
		start = host_now_ns();
		if (!asked || start - asked > 1000000000ULL) {
			ask_screen();
			asked = start;
		}
		while (R_SUCCEEDED(rc) && !shown && host_now_ns() - start < 200000000ULL) {
			rc = gsvSyncCheckNative(&sync, &before, &shown);
			if (R_FAILED(rc))
				host_log("gx: screen: when it shows a picture is not known any more (%#x)\n", rc);
			else if (!shown)
				svcSleepThread(250000);
		}
		pace_shown(given, shown ? host_now_ns() : 0);
	}
}

/* Each picture goes to the screen through this (build-nx.sh: --wrap). */
Result __real_vi2PresentLayer(Vi2Layer *layer, u8 slot, u32 image, const Vi2PresentOptions *options,
			      const Vi2Dependency *producer, u64 *slots, Vi2Dependency *release);
Result __wrap_vi2PresentLayer(Vi2Layer *layer, u8 slot, u32 image, const Vi2PresentOptions *options,
			      const Vi2Dependency *producer, u64 *slots, Vi2Dependency *release)
{
	static enum { NOT_YET, ASKED, WATCHING, FAILED } state;
	static Vi2Dependency before;
	int film = picture_time() && host_now_ns() - picture_time() < 1000000000ULL;
	u32 hz = __atomic_load_n(&screen_hz, __ATOMIC_RELAXED);
	Vi2PresentOptions soon = *options;
	Vi2Dependency mine;
	Vi2Display *display;
	Result rc;

	/* The window keeps every picture on the screen for a sixtieth of a
	 * second. One of a film that came sooner after one of the menus had to
	 * wait for that, and the film stuttered whenever they were there. */
	if (film && hz > 60) {
		soon.interval_numerator = 1;
		soon.interval_denominator = hz;
	}
	rc = __real_vi2PresentLayer(layer, slot, image, &soon, producer, slots, &mine);
	if (release)
		*release = mine;
	if (R_FAILED(rc)) {
		__atomic_store_n(&present_refused, rc, __ATOMIC_RELAXED);
		return rc;
	}
	if (state == NOT_YET) {
		/* The Switch 2's own screen can show 120 pictures a second, and
		 * then each when it is there. The window's still come 60 times a
		 * second: libounce asks for no more. */
		Result asked = nwindowGetVi2Display(nwindowGetDefault(), &display);

		if (R_SUCCEEDED(asked))
			asked = vi2SetDisplay120HzCapability(display, true);
		if (R_FAILED(asked))
			host_log("gx: screen: 120 pictures a second cannot be asked for (%#x)\n", asked);
		state = ASKED;
	}
	if (state != FAILED && film) {
		if (state == ASKED) {
			Result made = nx_thread_helper("screen", watch_screen, 0x8000, 0x2B);

			if (R_FAILED(made))
				host_log("gx: screen: no thread to watch it (%#x)\n", made);
			state = R_SUCCEEDED(made) ? WATCHING : FAILED;
		}
		mutexLock(&watched.lock);
		if (state == WATCHING && watched.in - watched.out < 8) {
			watched.pictures[watched.in % 8].before = before;
			watched.pictures[watched.in++ % 8].given = host_now_ns();
			pace_given();
			condvarWakeOne(&watched.more);
		}
		mutexUnlock(&watched.lock);
	}
	before = mine;
	return rc;
}
