/* console: nx/screen.c and nx/start.c as they are, with a console that is made up: the window is one of Vulkan's that nobody sees. For who has the screen when,
 * from the menu's text to the app's window, what screen.c does when the console is put into the dock and taken out, when a film has HDR, and when the console refuses a picture. It counts the pictures that reach the screen, and how each is */
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_vi.h>
static VkResult fake_instance(const VkInstanceCreateInfo *, const void *, VkInstance *);
static VkResult fake_surface(VkInstance, const void *, const void *, VkSurfaceKHR *);
static VkResult fake_chain(VkDevice, const VkSwapchainCreateInfoKHR *, const void *, VkSwapchainKHR *);
static VkResult fake_present(VkQueue, const VkPresentInfoKHR *);
static VkResult fake_next(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t *);
static VkResult fake_wait(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t);
#define vkCreateInstance fake_instance
#define vkCreateViSurfaceNN fake_surface
#define vkCreateSwapchainKHR fake_chain
#define vkQueuePresentKHR fake_present
#define vkAcquireNextImageKHR fake_next
#define vkWaitForFences fake_wait
#include "nx/start.c"
#include "nx/screen.c"
#undef vkCreateInstance
#undef vkCreateSwapchainKHR
#undef vkQueuePresentKHR
#undef vkAcquireNextImageKHR
#undef vkWaitForFences
#include <pthread.h>
#include <time.h>
#include <unistd.h>

static u32 console_width = 1920, console_height = 1080, chain_width, chain_height;
static volatile int slow_next;   /* ms that one picture takes longer */
static int hdr_tv, refused_large, lose_next, chains, trials_begun, trials_ended, bad;
static volatile int shown, libnx_has_it, light;   /* of the start screen's last picture */

/* gx/draw.c gets its memory here, too. */
static int refused_memory;   /* how many times there is none */
VkResult vkAllocateMemory(VkDevice d, const VkMemoryAllocateInfo *info, const VkAllocationCallbacks *a, VkDeviceMemory *made)
{
	if (refused_memory) {
		refused_memory--;
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	}
	return ((PFN_vkAllocateMemory)vkGetDeviceProcAddr(d, "vkAllocateMemory"))(d, info, a, made);
}

/* ---------- the window ---------- */
static VkResult fake_instance(const VkInstanceCreateInfo *info, const void *a, VkInstance *made)
{
	VkInstanceCreateInfo mine = *info;

	/* The display service lets only one register for pictures (gsvRegisterFrame()), and the driver does it here. */
	if (libnx_has_it)
		return VK_ERROR_INITIALIZATION_FAILED;
	mine.ppEnabledExtensionNames = (const char *[]){ VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME };
	mine.enabledLayerCount = 1;
	mine.ppEnabledLayerNames = (const char *[]){ "VK_LAYER_KHRONOS_validation" };
	return vkCreateInstance(&mine, a, made);
}
static VkResult fake_surface(VkInstance of, const void *info, const void *a, VkSurfaceKHR *made)
{
	PFN_vkCreateHeadlessSurfaceEXT make = (void *)vkGetInstanceProcAddr(of, "vkCreateHeadlessSurfaceEXT");

	return make(of, &(VkHeadlessSurfaceCreateInfoEXT){ VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT }, a, made);
}
Result __real_gsvCreateImage(const GsvImageLayout *layout, u32 memory, u32 *image) { return 0; }
static VkResult fake_chain(VkDevice d, const VkSwapchainCreateInfoKHR *info, const void *a, VkSwapchainKHR *made)
{
	chains++;
	chain_width = info->imageExtent.width;
	chain_height = info->imageExtent.height;
	__wrap_gsvCreateImage(&(GsvImageLayout){ 0 }, 0, &(u32){ 0 });
	return vkCreateSwapchainKHR(d, info, a, made);
}
Result __real_vi2PresentLayer(Vi2Layer *layer, u8 slot, u32 image, const Vi2PresentOptions *options, const Vi2Dependency *producer, u64 *slots,
			      Vi2Dependency *release)
{
	return refused_large && chain_width > 1920 ? 0x1234 : 0;
}
static VkResult fake_present(VkQueue q, const VkPresentInfoKHR *info)
{
	VkResult r = vkQueuePresentKHR(q, info);

	usleep(slow_next * 1000);
	slow_next = 0;
	if (lose_next) {
		lose_next--;
		return VK_ERROR_OUT_OF_DATE_KHR;
	}
	if (__wrap_vi2PresentLayer(NULL, 0, 0, &(Vi2PresentOptions){ 1, 60 }, NULL, NULL, NULL))
		return VK_ERROR_SURFACE_LOST_KHR;
	shown++;
	return r;
}

/* The screen has the picture that is asked for next until `until`: what is to be signalled then, a fence or a semaphore, is not before. */
static uint64_t until;
static volatile int asked;
static VkFence with_it;
static VkEvent let_it_go;
static void hold_queue(VkSemaphore then)   /* all on the queue waits, as on the console */
{
	VkCommandPool pool;
	VkCommandBuffer waits;

	vkCreateCommandPool(device, &(VkCommandPoolCreateInfo){ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }, NULL, &pool);
	vkAllocateCommandBuffers(device, &(VkCommandBufferAllocateInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 }, &waits);
	vkCreateEvent(device, &(VkEventCreateInfo){ VK_STRUCTURE_TYPE_EVENT_CREATE_INFO }, NULL, &let_it_go);
	vkBeginCommandBuffer(waits, &(VkCommandBufferBeginInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO });
	vkCmdWaitEvents(waits, 1, &let_it_go, VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, NULL, 0, NULL, 0, NULL);
	vkEndCommandBuffer(waits);
	queue_lock();
	vkQueueSubmit(queue, 1, &(VkSubmitInfo){ VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &waits,
		.signalSemaphoreCount = 1, .pSignalSemaphores = &then }, VK_NULL_HANDLE);
	queue_unlock();
}
static VkResult fake_next(VkDevice d, VkSwapchainKHR of, uint64_t wait, VkSemaphore ready, VkFence fence, uint32_t *i)
{
	VkResult r;

	with_it = fence;
	if (!ready || host_now_ns() >= until) {
		r = vkAcquireNextImageKHR(d, of, wait, ready, fence, i);
		asked = 1;
		return r;
	}
	vkCreateFence(d, &(VkFenceCreateInfo){ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }, NULL, &fence);
	r = vkAcquireNextImageKHR(d, of, wait, VK_NULL_HANDLE, fence, i);
	vkWaitForFences(d, 1, &fence, 1, UINT64_MAX);
	hold_queue(ready);
	asked = 1;
	return r;
}
static VkResult fake_wait(VkDevice d, uint32_t count, const VkFence *fences, VkBool32 all, uint64_t wait)
{
	uint64_t now = host_now_ns();

	if (fences[0] == with_it && now < until)
		usleep((until - now) / 1000);
	return vkWaitForFences(d, count, fences, all, wait);
}

/* ---------- the console ---------- */
Handle nx_screen_thread;
void consoleInit(void *c) { libnx_has_it = 1; bad += screen != NOT_OPEN; }
void consoleExit(void *c) { libnx_has_it = 0; }
int splash_open(void) { return 0; }
void splash_close(void) { }
void splash_say(const char *what, const char *buttons) { }
void splash_draw(uint32_t *picture, int stride, float seconds, long done, int brightness, int whole)
{
	light = brightness;
	memset(picture, brightness * 255 / 256, stride * SPLASH_HEIGHT * 4);
}
bool appletMainLoop(void) { return true; }
void padUpdate(PadState *pad) { }
u64 padGetButtonsDown(PadState *pad) { return 0; }
NX_NORETURN void nx_leave(void) { exit(1); }
void nx_hand_back(void) { }
Result svcSetThreadPriority(Handle thread, int priority) { return 0; }
static void (*thread_runs)(void *);
static void *thread_start(void *arg) { thread_runs(arg); return NULL; }
int host_thread_start(void (*fn)(void *), void *arg) { pthread_t t; thread_runs = fn; return pthread_create(&t, NULL, thread_start, arg); }
void host_thread_exit(void) { pthread_exit(NULL); }
int nx_trial_failed(const char *name) { return 0; }
int host_trial_begin(const char *name) { trials_begun++; return 1; }
void host_trial_end(const char *name) { trials_ended++; }
Result nx_thread_helper(const char *what, void (*run)(void *), size_t stack, int priority) { return 0; }
uint64_t host_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ULL + t.tv_nsec; }
void host_log(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }
struct host_lock { Mutex lock; };
struct host_lock *host_lock_new(void) { return calloc(1, sizeof(struct host_lock)); }
void host_lock_acquire(struct host_lock *l) { mutexLock(&l->lock); }
void host_lock_release(struct host_lock *l) { mutexUnlock(&l->lock); }
void update_watch(void) { }
uint64_t picture_time(void) { return host_now_ns(); }
void pace_screen(int hz, int variable) { }
void pace_shown(uint64_t given, uint64_t at) { }
void pace_given(void) { }
Result fake_ask(int command, void *out)
{
	struct { u64 format; u16 peak, unknown[3]; } light = { hdr_tv ? 2 : 0, hdr_tv ? 1000 : 0 };
	u16 white = hdr_tv ? 250 : 0;

	if (command == 104)
		memcpy(out, &light, sizeof(light));
	else
		memcpy(out, &white, sizeof(white));
	return 0;
}
NWindow *nwindowGetDefault(void) { static NWindow w; return &w; }
Result nwindowSetModeDimensions(NWindow *w, u32 a, u32 b, u32 c, u32 d) { return 0; }
Result nwindowSetDimensions(NWindow *w, u32 width, u32 height) { console_width = width; console_height = height; return 0; }
Result nwindowGetDimensions(NWindow *w, u32 *width, u32 *height) { *width = console_width; *height = console_height; return 0; }
Result nwindowGetVi2Display(NWindow *w, Vi2Display **display) { static Vi2Display d; *display = &d; return 0; }
Service *vi2GetServiceSession(void) { return NULL; }
Handle threadGetCurHandle(void) { return 1; }
void svcSleepThread(int64_t ns) { usleep(ns / 1000); }
void mutexLock(Mutex *m) { pthread_mutex_lock(m); }
bool mutexTryLock(Mutex *m) { return !pthread_mutex_trylock(m); }
void mutexUnlock(Mutex *m) { pthread_mutex_unlock(m); }
void condvarWait(CondVar *c, Mutex *m) { pthread_cond_wait(c, m); }
void condvarWakeOne(CondVar *c) { pthread_cond_signal(c); }
Result gsvOpenSync(GsvSync *s) { return 1; }
Result gsvSyncCheckNative(GsvSync *s, Vi2Dependency *d, bool *is) { return 1; }
Result vi2QueryDisplayRefreshRate(Vi2Display *d, u32 *hz, bool *variable) { return 1; }
Result vi2QueryDisplayModeCapability(Vi2Display *d, Vi2DisplayModeCapability *can) { return 1; }
Result vi2QueryDisplayBufferMaxResolution(Vi2Display *d, u32 *level) { return 1; }
Result vi2SetDisplay120HzCapability(Vi2Display *d, bool on) { return 0; }

/* ---------- what happens to it ---------- */
static uint8_t *pixels;
static void show_some(const char *what, int pictures, const struct picture *film, u32 width, int hdr, int lost)
{
	int before = shown;

	for (int i = 0; i < pictures; i++)
		host_present(i % 3 == 2 ? NULL : pixels, 1920, 1080, 1920 * 4, i % 2 * 100, i % 2 ? 200 : 1080, film, 1);
	if (shown - before != pictures - lost || chain_width != width || screen_hdr != hdr || host_screen_changed() != (large_screen == LARGE_ON_TRIAL)) {
		bad++;
		printf("WRONG: ");
	}
	printf("%s: %d of %d pictures, of %ux%u%s, %d swapchains so far, trials %d begun %d ended\n", what, shown - before, pictures, chain_width, chain_height,
	       screen_hdr ? " with HDR" : "", chains, trials_begun, trials_ended);
}

/* Another picture of it, black: its memory is draw.c's once it was shown. */
static void film_comes(struct picture *film)
{
	size_t size = film->width * film->height * 3 / 2;

	film->serial++;
	memset(picture_room(&film->room, size), 0, size);
}

/* What the menus draw while the screen still has the picture that comes next: it does not wait for the screen. */
static void *show_one(void *film) { host_present(pixels, 1920, 1080, 1920 * 4, 0, 1080, film, 1); return NULL; }
static void draw_meanwhile(const struct picture *film)
{
	enum { HELD = 500 };   /* ms */
	VkFence done;
	pthread_t shows;
	uint64_t start;
	int ms;

	vkCreateFence(device, &(VkFenceCreateInfo){ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }, NULL, &done);
	asked = 0;
	until = host_now_ns() + HELD * 1000000ULL;
	pthread_create(&shows, NULL, show_one, (void *)film);
	while (!asked)
		usleep(1000);
	start = host_now_ns();
	queue_lock();
	vkQueueSubmit(queue, 1, &(VkSubmitInfo){ VK_STRUCTURE_TYPE_SUBMIT_INFO }, done);
	queue_unlock();
	vkWaitForFences(device, 1, &done, 1, HELD * 1000000ULL);
	if (let_it_go)
		vkSetEvent(device, let_it_go);
	ms = (host_now_ns() - start) / 1000000;
	pthread_join(shows, NULL);
	if (ms > 50) {
		bad++;
		printf("WRONG: ");
	}
	printf("the menus' drawing while the screen has the next picture: %d ms\n", ms);
}

int main(void)
{
	struct picture film = {
		.width = 640, .height = 360, .right = 1920, .bottom = 1080, .serial = 1,
		.colours = { .space = GX_BT2020, .transfer = GX_PQ, .primaries = GX_BT2020 },
	};

	nx_console_back();   /* the menu's text, before the start screen */
	if (nx_start_screen_open()) {
		printf("WRONG: the start screen is not there\n");
		return 1;
	}
	while (light < 256 || shown < 10)
		usleep(1000);
	pixels = calloc(1920 * 1080, 4);
	for (int i = 0; i < 5; i++) {   /* nothing to see yet, however it is drawn: the start screen stays */
		host_present(pixels, 1920, 1080, 1920 * 4, 0, 1080, NULL, 1);
		bad += draw_layers(NULL, 0, 1920, 1080) != 0;
		host_present_drawn(1920, 1080, NULL, 1);
	}
	if (nx_console_on != SCREEN_START || light < 256 || chain_width != 1920) {
		bad++;
		printf("WRONG: ");
	}
	printf("the start screen: %d pictures\n", shown);
	pixels[0] = 9;
	slow_next = 1500;   /* the window waits for the start screen all the same */
	host_present(pixels, 1920, 1080, 1920 * 4, 0, 1080, NULL, 1);
	if (nx_console_on != SCREEN_GIVEN || light || screen != OPEN) {
		printf("WRONG: the start screen is still there\n");
		return 1;
	}
	usleep(300000);   /* until it is out of the dark */
	show_some("in the hand", 10, NULL, 1920, 0, 0);
	console_width = 3840, console_height = 2160;
	show_some("in the dock, a TV of 4K", 40, NULL, 3840, 0, 0);
	hdr_tv = 1;
	film_comes(&film);
	show_some("a film with HDR there", 40, &film, 3840, 1, 0);
	show_some("the menus again", 5, NULL, 3840, 0, 0);
	console_width = 1920, console_height = 1080, hdr_tv = 0;
	usleep(1100000);   /* it is asked once a second */
	film_comes(&film);
	show_some("in the hand, that film", 5, &film, 1920, 0, 0);
	draw_meanwhile(&film);
	film.width = 1280;   /* another film, for which there is no memory at first: more pictures than the window has images */
	film.height = 720;
	film_comes(&film);
	refused_memory = 12;
	show_some("a film without memory", 12, &film, 1920, 0, 0);
	if (refused_memory) {
		bad++;
		printf("WRONG: %d more were expected\n", refused_memory);
	}
	show_some("and with it", 5, &film, 1920, 0, 0);
	lose_next = 1;
	show_some("the window is lost once", 5, NULL, 1920, 0, 0);
	lose_next = 3;
	show_some("and as often as it is tried", 5, NULL, 1920, 0, 1);
	large_screen = NO_LARGE_YET;
	refused_large = 1;
	console_width = 3840, console_height = 2160;
	show_some("a TV whose size is refused", 20, NULL, 1920, 0, 0);
	return bad > 0;
}
