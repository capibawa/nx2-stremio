/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * host_nx.c - the host layer and entry point for Horizon (Nintendo Switch,
 * libnx). The LKL host operations are the ones of nro/source/nx_host.c.
 *
 * On the SD card:
 *   sdmc:/gx/sysroot/      copied to the root of the LKL filesystem
 *   sdmc:/gx/programs.txt  one command per line, offered as a menu, under the
 *                          name in brackets if it starts with one. Before the
 *                          program: -t traces the guest's syscalls, -b gives
 *                          a headless Chromium the screen and the controls
 *                          (cdp.c; the keys are at host_input()), -w is a
 *                          Wayland display for one with a window (wl.c), @<image>
 *                          takes an ext4 image of sdmc:/gx as the root instead
 *                          of the sysroot, ><file> copies a guest file to
 *                          sdmc:/gx when the guest exits
 *   sdmc:/gx/gx.log        everything gx and the guest print
 *
 * The screen is the text console until the guest creates an EGL window
 * surface, which takes the screen over; the console comes back when the guest
 * calls eglTerminate(). Meanwhile text only goes to the log.
 *
 * Guest memory. Horizon has no mmap: the only way to put memory at an address
 * of our choosing, and the only memory that can be made executable, is "code
 * memory", an alias of heap pages (svcMapProcessCodeMemory). So the arena is
 * a reserved range of addresses, and committing pages maps pages of a pool
 * taken from the heap. Protections follow the kernel's rules:
 *   - never writable and executable at once;
 *   - a page stays "code" (None, R or RX at will) until it is made writable,
 *     which turns it into "data" (None, R or RW at will) for good;
 *   - a data page becomes code again only by unmapping and remapping it,
 *     which keeps its contents but leaves a short window without the page.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <dirent.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <switch.h>
#include <kaihen.h>
#include <sys/iosupport.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <png.h>
#include <turbojpeg.h>
#include <zlib.h>
#include <lkl.h>
#include <lkl_host.h>
#include "gx.h"
#include "nat.h"
#include "cdp.h"
#include "wl.h"
#include "glwin.h"
#include "video.h"
#include "pace.h"
#include "picture.h"
#include "sound.h"
#include "overlay.h"
#include "update.h"
#include "version.h"
#include "keys.h"
#include <math.h>

/* Where everything is on the SD card: the root image next to the program, the
 * log, and programs.txt if there is to be a menu. */
#define GX_DIR "sdmc:/switch/nx2-stremio"
/* What runs when there is no programs.txt: the official Stremio TV app in the
 * Android Translation Layer. Both, and Android's core library, were compiled
 * ahead of time (oat/ next to them), since a program here has no memory it can
 * write code to and then run.
 * HeapMaxFree, as on Android devices: with the runtime's 2 MB it collects
 * garbage twice as often.
 * -T: B is Escape, the app's Back. -l: its pictures are drawn by the
 * processor, and 1080p is more than twice the work. */
#define DEFAULT_COMMAND \
	"-w -T -l -c3 @nx2-stremio.img =stremio-data.ext4 /usr/bin/stremio-start " \
	"/usr/bin/android-translation-layer /root/stremio/stremio-tv.apk -X -Xmx" STR(JAVA_HEAP_MB) "m -X -Xusejit:false " \
	"-X -Xnoimage-dex2oat -X -XX:DisableHSpaceCompactForOOM -X -XX:HeapMaxFree=8m -w " STR(WL_SCREEN_WIDTH) " -h " STR(WL_SCREEN_HEIGHT)
/* The kernel's memory holds every file that is not on the root image (its
 * /tmp, a browser's profile and cache) and its network buffers: a browser on
 * a busy site went through 192 MB and the kernel panicked. With a profile
 * on a disk of its own and the page cache dropped when little is free
 * (gsys.c), 400 of 512 MB stayed free while a browser played videos. At
 * 384 MB, 200 to 300 stayed free, most of the rest a cache it can drop, while
 * the guest ran out of its 1.6 GB (a game of a page, then another site). At
 * 256, 130 stayed free and 40 to 60 could not be dropped (/tmp and shared
 * memory files): 192, and the guest has the difference.
 *
 * nohz=off: the kernel's tick keeps going when it has nothing to do. Without
 * it, each time it went idle and back (several times a syscall when threads
 * take turns) it stopped and restarted its tick, each a wake of the host
 * thread that is its timer: two threads making syscalls at once paid 55 us a
 * call and 35 with it, and a page animating 400 boxes went from 27 to 38
 * pictures a second. -xh in programs.txt starts the kernel without it. */
#define KERNEL_MEM_MB 192
#define STR_(x) #x
#define STR(x) STR_(x)
#define KERNEL_ARGS "mem=" STR(KERNEL_MEM_MB) "M loglevel=4 nohz=off"
#define KERNEL_ARGS_NOHZ "mem=" STR(KERNEL_MEM_MB) "M loglevel=4"
static const size_t kernel_mem = (size_t)KERNEL_MEM_MB << 20;
static size_t peak_host_heap;
extern int lkl_blk_sync;   /* gx/lkl/virtio_blk.c */
/* Left to malloc for stacks (a megabyte a thread, eighty threads), libnx, the
 * GPU driver and the video decoder, whose pictures are here too: with 256 MB a
 * third 1080p video in a row left no stack for a new thread, and a game of a
 * page (WebGL) then a video had the host use 320 MB and its shaders fail at
 * 300. YouTube, going from page to page with a video decoder open (60 MB
 * each) and a preview opening another, went to 470 MB and lost the GPU at
 * 448. Less when the homebrew runs as an applet and the whole heap is a few
 * hundred megabytes. */
#define HEAP_KEPT (512UL << 20)
#define HEAP_KEPT_SMALL (48UL << 20)
#define POOL_WORTH_IT (192UL << 20)
#define POOL_MAX ((2048UL - 16) << 20)   /* see host_reserve() */
/* Host functions called for the guest (the GL driver) run on these too. On
 * the Switch 2 the driver is Zink over NVK, whose shader compiler (NIR, NAK)
 * wants more than Mesa for the Switch did, and an overflow there is a fault,
 * which ends the process without a word. Not more: the stacks
 * are in the stack region, of which the images take most (host_reserve()). */
#ifdef __SWITCH2__
#define MAIN_STACK (4UL << 20)
#define THREAD_STACK (2UL << 20)
#else
#define MAIN_STACK (4UL << 20)
#define THREAD_STACK (1UL << 20)
#endif
/* The only priority Horizon time-slices: guest threads may spin. */
#define GUEST_PRIO 0x3B

/* The cores our threads may run on: those the system gives the program
 * (svcGetInfo), which on the Switch 1 are three and on the Switch 2 more;
 * three had been written in, which left the Switch 2's others idle. */
static u64 cores = 0x7;
static int core_list[64] = { 0, 1, 2 }, core_count = 3;

static void cores_init(void)
{
	u64 mask = 0;

	if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) && mask) {
#ifdef __SWITCH2__
		cores = mask;
#else
		cores = mask & 0x7 ? mask & 0x7 : mask;
#endif
	}
	core_count = 0;
	for (int i = 0; i < 64; i++)
		if (cores >> i & 1)
			core_list[core_count++] = i;
}

static Mutex print_lock, mem_lock, screen_lock;
static FILE *log_file;
static volatile int finished;
static int quit_wanted;   /* Quit, chosen in the overlay, or the program ended */
/* Something died that the guest cannot go on without: the main thread then
 * says so on the screen, where the browser's last picture would otherwise
 * stay as if it had frozen, and ends the program. ran_out: memory was
 * refused before it, the likely reason. */
static int wayland;   /* -w: the program wants a Wayland display (wl.c) */
static int browser;   /* -b: the program is a Chromium to drive (cdp.c) */
static int profiling;   /* -p: diagnostics in the log, see watchdog() and profiler() */
static volatile int crashed, ran_out;
/* What of ours is on the screen; changed under screen_lock. The start screen
 * is for a program with a window (-w), which takes its place; the log is then
 * in its file only. */
enum { SCREEN_GIVEN, SCREEN_LOG, SCREEN_START };
static volatile int console_on;

/* What the start screen says: the guest sets it (gx_start_say(),
 * gx_start_ask()), display() draws it, the main thread answers. */
#define START_COMES_NS 350000000ULL
#define START_FADES_NS 150000000ULL
static Mutex start_lock;
static char start_text[400] = "Starting";
static long start_done = OVERLAY_START_WORKS;
static const char *start_buttons;   /* a line "A Try again" each; NULL: nothing is asked */
static volatile char start_answer;   /* the button pressed, or 0 */
static Framebuffer start_screen;
static volatile int start_ends;   /* 1: it is to fade out; 2: it has */

#ifdef __SWITCH2__
/* libounce's own (display/cpu_window.h). */
typedef struct CpuWindow CpuWindow;
CpuWindow *cpuwinGet(NWindow *window);
u32 cpuwinPixelOffset(u32 width, u32 x, u32 y);
Result cpuwinPresentImage(CpuWindow *window, u32 image);

/* framebufferEnd() converts all of the picture, dot by dot, which takes longer
 * than the screen shows one: this only what moves in it, unless it is whole.
 * Where a dot of the image is, is the sum of what its column and its row say;
 * blocks of 16 x 128 dots are 8 KB, one after another from the left. */
static void start_screen_show(const u32 *picture, u32 stride, int whole)
{
	enum { WIDTH = OVERLAY_START_WIDTH, HEIGHT = OVERLAY_START_HEIGHT, BLOCK = 128 };
	static u32 columns[WIDTH / 4], rows[HEIGHT];
	NWindow *window = start_screen.win;
	u8 *image = (u8 *)start_screen.buf + window->cur_slot * start_screen.fb_size;
	Result rc;

	if (!columns[1]) {
		for (int x = 0; x < WIDTH; x += 4)
			columns[x / 4] = cpuwinPixelOffset(WIDTH, x, 0);
		for (int y = 0; y < HEIGHT; y++)
			rows[y] = cpuwinPixelOffset(WIDTH, 0, y);
	}
	for (int top = 0; top < HEIGHT; top += BLOCK) {
		int widest = 0;

		for (int y = top; y < top + BLOCK && y < HEIGHT; y++) {
			int width = whole ? WIDTH : overlay_start_moves(y);

			for (int x = 0; x < width; x += 4)
				memcpy(image + rows[y] + columns[x / 4], picture + y * stride + x, 16);
			if (width > widest)
				widest = width;
		}
		armDCacheFlush(image + rows[top], widest * BLOCK * sizeof(u32));
	}
	rc = cpuwinPresentImage(cpuwinGet(window), window->cur_slot);
	if (R_FAILED(rc))
		diagAbortWithResult(rc);
}
#else
static void start_screen_show(const u32 *picture, u32 stride, int whole)
{
	framebufferEnd(&start_screen);
}
#endif

/* The next picture of the start screen. It waits for the screen to take the last
 * one, which keeps the pace. */
static void start_screen_draw(void)
{
	static char drawn_text[sizeof(start_text)];
	static const char *drawn_buttons;
	static int drawn_brightness;
	static int behind;   /* how many of the two images lack more than what moves */
	static u64 clock, opened_at, ends_at, work, most;
	static unsigned count;
	const u64 frame = 1000000000 / 60;
	char text[sizeof(start_text)];
	const char *buttons;
	int brightness;
	long done;
	s64 late;
	u32 stride, *picture;
	u64 began;

	mutexLock(&start_lock);
	strcpy(text, start_text);
	done = start_done;
	buttons = start_buttons;
	mutexUnlock(&start_lock);
	if (buttons != drawn_buttons || strcmp(text, drawn_text)) {
		overlay_start_say(text, buttons);
		strcpy(drawn_text, text);
		drawn_buttons = buttons;
		behind = 2;
	}
	picture = framebufferBegin(&start_screen, &stride);
	stride /= sizeof(u32);
	/* In even steps, though the thread does not wake at the same moment of each. */
	began = host_now_ns();
	late = began - (clock + frame);
	clock += frame + (late < 100000000 ? late / 8 : late);
	if (!opened_at)
		opened_at = clock;
	if (start_ends && !ends_at)
		ends_at = clock;
	brightness = 256 * fminf(1, (float)(clock - opened_at) / START_COMES_NS) *
		     (ends_at ? fmaxf(0, 1 - (float)(clock - ends_at) / START_FADES_NS) : 1);
	if (brightness != drawn_brightness)
		behind = 2;
	drawn_brightness = brightness;

	overlay_start_draw(picture, stride, (clock - opened_at) / 1e9f, done, brightness, behind > 0);
	start_screen_show(picture, stride, behind > 0);
	if (behind)
		behind--;
	began = host_now_ns() - began;
	work += began;
	count++;
	if (began > most)
		most = began;
	if (ends_at && !brightness) {
		host_log("gx: start screen: %u pictures, %.1f ms of work for one, %.1f at most\n", count, work / count / 1e6, most / 1e6);
		start_ends = 2;
	}
}

/* In the place of the log. */
static Result start_screen_open(void)
{
	Result r;

	mutexLock(&screen_lock);
	if (console_on == SCREEN_LOG)
		consoleExit(NULL);
	/* As large as the Switch 2's own screen. */
	r = overlay_start_open() ? MAKERESULT(Module_Libnx, LibnxError_OutOfMemory) :
	    framebufferCreate(&start_screen, nwindowGetDefault(), OVERLAY_START_WIDTH, OVERLAY_START_HEIGHT, PIXEL_FORMAT_RGBA_8888, 2);
	if (R_SUCCEEDED(r))
		r = framebufferMakeLinear(&start_screen);
	console_on = R_SUCCEEDED(r) ? SCREEN_START : SCREEN_GIVEN;
	mutexUnlock(&screen_lock);
	return r;
}

static void screen_close(void)
{
	if (console_on == SCREEN_LOG) {
		consoleExit(NULL);
	} else if (console_on == SCREEN_START) {
		framebufferClose(&start_screen);
		overlay_start_close();
	}
	console_on = SCREEN_GIVEN;
}

static void start_screen_set(const char *text, long done, const char *buttons)
{
	mutexLock(&start_lock);
	snprintf(start_text, sizeof(start_text), "%s", text);
	start_done = done;
	start_buttons = buttons;
	start_answer = 0;
	mutexUnlock(&start_lock);
}

/* One of the start screen's buttons was pressed: which, or 0. */
static char start_screen_pressed(PadState *pad)
{
	u64 down = padGetButtonsDown(pad);
	char pressed = down & HidNpadButton_A ? 'A' : down & HidNpadButton_B ? 'B' : down & HidNpadButton_Plus ? '+' : 0;

	mutexLock(&start_lock);
	for (const char *b = start_buttons; pressed && b; b = strchr(b, '\n') ? strchr(b, '\n') + 1 : NULL)
		if (*b == pressed)
			start_answer = pressed;
	pressed = start_answer;
	mutexUnlock(&start_lock);
	return pressed;
}

/* gxhost.h's: what the program that starts is doing, and how far it is. */
void gx_start_say(const char *text, long done)
{
	start_screen_set(text, done, NULL);
}

/* What went wrong. Waits for A (1) or + (0). */
long gx_start_ask(const char *text, int again)
{
	char answer;

	start_screen_set(text, OVERLAY_START_WAITS, again ? "A Try again\n+ Close" : "+ Close");
	while (!(answer = start_answer))
		svcSleepThread(20000000ULL);
	start_screen_set(answer == 'A' ? "Starting" : "Closing", OVERLAY_START_WORKS, NULL);
	return answer == 'A';
}

/*
 * The console and whoever takes the screen from it. The console draws under
 * screen_lock, and only under it: when libnx fails to get a buffer to draw in
 * (which happens, for a reason still unknown), the thread that draws stops
 * for good inside libnx, lock in hand, and nothing else may depend on it.
 */
static void console_off(void)
{
	int locked = 0;

	/* display() draws all the time: it has to leave the lock alone first. */
	start_ends = 1;
	for (int i = 0; i < 100 && console_on == SCREEN_START && start_ends == 1; i++)
		svcSleepThread(5000000ULL);
	for (int i = 0; i < 50 && !(locked = mutexTryLock(&screen_lock)); i++)
		svcSleepThread(10000000ULL);
	if (!locked) {
		/* The thread that draws is stuck: take the window as it is. */
		console_on = SCREEN_GIVEN;
		nwindowReleaseBuffers(nwindowGetDefault());
		return;
	}
	screen_close();
	mutexUnlock(&screen_lock);
}

static void console_back(void)
{
	if (!mutexTryLock(&screen_lock))
		return;
	if (!console_on) {
		consoleInit(NULL);
		console_on = SCREEN_LOG;
	}
	mutexUnlock(&screen_lock);
}

/* ---------- console, logging ---------- */

/* Where the thread that has print_lock is, for the watchdog to tell when it
 * never lets go: 1 the console, 2 the log. */
static volatile int print_stage;

/*
 * The log as it is written, for whoever reads it on the network (port
 * LOG_PORT, log_server()): the last LOG_RING bytes, then what comes, as it
 * comes. The card has it only a quarter of a second later, and only once
 * the program is left; this is the way to watch a browser running, and to
 * see its last lines when it dies without a word (the Switch 2's way).
 */
#define LOG_PORT 6100
#define LOG_RING (512 << 10)
static char log_ring[LOG_RING];
static volatile u64 log_ring_end;   /* bytes ever written; under print_lock */

static void log_ring_add(const void *buf, size_t len)
{
	const char *p = buf;

	for (size_t i = 0; i < len; i++)
		log_ring[(log_ring_end + i) % LOG_RING] = p[i];
	__atomic_store_n(&log_ring_end, log_ring_end + len, __ATOMIC_RELEASE);
}

/* Without a thread of its own (log_tick(), from host_input()): the process
 * may have so many, and the Switch's limit (0x10801) had a browser of four
 * tabs refused one, and end. */
static int log_listener = -1, log_client = -1;
static u64 log_sent;

static void log_server_start(void)
{
	int listener = socket(AF_INET, SOCK_STREAM, 0), one = 1;
	struct sockaddr_in at = { .sin_family = AF_INET, .sin_port = htons(LOG_PORT) };

	setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	if (listener < 0 || bind(listener, (struct sockaddr *)&at, sizeof(at)) || listen(listener, 2) ||
	    fcntl(listener, F_SETFL, fcntl(listener, F_GETFL, 0) | O_NONBLOCK) < 0) {
		host_log("gx: no log on the network (%d)\n", errno);
		if (listener >= 0)
			close(listener);
		return;
	}
	log_listener = listener;
	host_log("gx: the log is on the network too, port %d\n", LOG_PORT);
}

/* What the reader has not had yet, as much as goes without waiting. */
static void log_tick(void)
{
	if (log_listener < 0)
		return;
	if (log_client < 0) {
		int client = accept(log_listener, NULL, NULL);
		u64 end;

		if (client < 0)
			return;
		fcntl(client, F_SETFL, fcntl(client, F_GETFL, 0) | O_NONBLOCK);
		log_client = client;
		end = __atomic_load_n(&log_ring_end, __ATOMIC_ACQUIRE);
		log_sent = end > LOG_RING ? end - LOG_RING : 0;
	}
	for (int i = 0; i < 16; i++) {
		u64 end = __atomic_load_n(&log_ring_end, __ATOMIC_ACQUIRE);
		char chunk[4096];
		size_t n = 0;
		ssize_t r;

		if (end - log_sent > LOG_RING)
			log_sent = end - LOG_RING;   /* fell behind: what is still there */
		while (log_sent + n < end && n < sizeof(chunk)) {
			chunk[n] = log_ring[(log_sent + n) % LOG_RING];
			n++;
		}
		if (!n)
			return;
		r = send(log_client, chunk, n, 0);
		if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return;
		if (r <= 0) {
			close(log_client);
			log_client = -1;
			return;
		}
		log_sent += (u64)r;
	}
}

/*
 * What the card has yet to be given. Only log_writer() waits for the card: a
 * line in every twentieth of a second did it before, 25 ms of whichever thread
 * said it (over a second of a start that loads 190 libraries).
 */
static char log_waiting[256 << 10];
static size_t log_waiting_len;   /* under print_lock */
static Mutex log_file_lock;      /* taken before print_lock */

/* Under print_lock. 0: no room. */
static int log_queue(const void *buf, size_t len)
{
	if (len > sizeof(log_waiting) - log_waiting_len)
		return 0;
	memcpy(log_waiting + log_waiting_len, buf, len);
	log_waiting_len += len;
	return 1;
}

/* What fflush() writes is the file system's, in its own process: a program
 * that dies loses only what was not written yet. fsync() ("commit") is for the
 * console switched off. Returns how much there was. */
static size_t write_log(int commit)
{
	static char out[sizeof(log_waiting)];
	size_t len;

	mutexLock(&log_file_lock);
	mutexLock(&print_lock);
	len = log_waiting_len;
	memcpy(out, log_waiting, len);
	log_waiting_len = 0;
	mutexUnlock(&print_lock);
	if (log_file && (len || commit)) {
		fwrite(out, 1, len, log_file);
		fflush(log_file);
		if (commit)
			fsync(fileno(log_file));
	}
	mutexUnlock(&log_file_lock);
	return len;
}

/* Often: a program that is ended by a fault loses what was not written yet, and
 * its last lines are what tells where. The network has every line at once
 * (log_ring). */
static void log_writer(void *arg)
{
	u64 started = armGetSystemTick(), committed = started;
	int uncommitted = 0;

	for (;;) {
		u64 now = armGetSystemTick();
		int commit = uncommitted && armTicksToNs(now - committed) > 2000000000ULL;

		if (write_log(commit))
			uncommitted = 1;
		if (commit) {
			uncommitted = 0;
			committed = now;
		}
		svcSleepThread(gx_trace ? 20000000ULL :
			       armTicksToNs(now - started) < 20000000000ULL ? 50000000ULL : 20000000ULL);
	}
}

void host_console_write(int fd, const void *buf, size_t len)
{
	/* In pieces that log_queue() has room for. */
	for (; len > sizeof(log_waiting); len -= sizeof(log_waiting)) {
		host_console_write(fd, buf, sizeof(log_waiting));
		buf = (const char *)buf + sizeof(log_waiting);
	}
	mutexLock(&print_lock);
	log_ring_add(buf, len);
	print_stage = 1;
	/* The console only under screen_lock: libnx takes a buffer of the
	 * screen when text is drawn as well as in consoleUpdate(), and two
	 * threads doing so at once stopped both for good, this one with the
	 * log in hand and every thread of the kernel waiting on it. Not for
	 * long either: the text is in the log anyway. */
	/* Not the traced syscalls ("[<thread>] sys"): the screen is slow. */
	if (console_on == SCREEN_LOG && !(gx_trace && len > 1 && ((const char *)buf)[0] == '[' && ((const char *)buf)[1] != ' ')) {
		int locked = 0;

		for (int i = 0; i < 20 && !(locked = mutexTryLock(&screen_lock)); i++)
			svcSleepThread(1000000ULL);
		if (locked) {
			if (console_on == SCREEN_LOG)
				fwrite(buf, 1, len, stdout);
			mutexUnlock(&screen_lock);
		}
	}
	print_stage = 2;
	/* Full: the card first, by whoever has more to say. */
	while (log_file && !log_queue(buf, len)) {
		mutexUnlock(&print_lock);
		write_log(0);
		mutexLock(&print_lock);
	}
	print_stage = 0;
	mutexUnlock(&print_lock);
}

#ifdef __SWITCH2__
static ssize_t stderr_to_log(struct _reent *r, void *fd, const char *ptr, size_t len)
{
	host_console_write(2, ptr, len);
	return len;
}
#endif

static void sync_log(void)
{
	write_log(1);
}

/* The file of a trial holds the build that began it. */
static const char this_build[] = __DATE__ " " __TIME__;

static void trial_path(char path[static 128], const char *name)
{
	snprintf(path, 128, GX_DIR "/%s.trial", name);
}

static int trial_failed(const char *name)
{
	char path[128], build[sizeof(this_build)] = "";
	FILE *file;

	trial_path(path, name);
	file = fopen(path, "r");
	if (!file)
		return 0;
	fread(build, 1, sizeof(build) - 1, file);
	fclose(file);
	if (strcmp(build, this_build))
		return 0;
	host_log("gx: the program ended during %s last time (%s)\n", name, path);
	return 1;
}

int host_trial_begin(const char *name)
{
	char path[128];
	FILE *file;

	/* Closing the app at that moment looks the same as a crash, so this
	 * start does without, and the next one tries again. */
	if (trial_failed(name)) {
		host_trial_end(name);
		return 0;
	}
	trial_path(path, name);
	file = fopen(path, "w");
	if (!file || fwrite(this_build, 1, sizeof(this_build) - 1, file) != sizeof(this_build) - 1 ||
	    fflush(file) || fsync(fileno(file)))
		host_log("gx: %s cannot be written: if %s ends the program, it will again\n", path, name);
	if (file)
		fclose(file);
	return 1;
}

void host_trial_end(const char *name)
{
	char path[128];

	trial_path(path, name);
	if (remove(path))
		host_log("gx: %s cannot be deleted\n", path);
}

void host_log(const char *fmt, ...)
{
	char buf[512];
	va_list ap;
	int n;

	static u64 started;
	int at = 0;

	/* The lines of our own say when, in seconds from the start. */
	if (!started)
		started = armGetSystemTick();
	if (fmt[0] == 'g' && fmt[1] == 'x' && fmt[2] == ':') {
		u64 ms = armTicksToNs(armGetSystemTick() - started) / 1000000;

		at = snprintf(buf, sizeof(buf), "[%4lu.%03lu] ", (unsigned long)(ms / 1000),
			      (unsigned long)(ms % 1000));
	}
	va_start(ap, fmt);
	n = at + vsnprintf(buf + at, sizeof(buf) - at, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(buf) - 1)
		n = sizeof(buf) - 1;
	host_console_write(2, buf, n);
}

/* ---------- memory ---------- */

#define PG_MAPPED 0x80
#define PG_DATA 0x40   /* was made writable: no longer "code" for the kernel */
/* The protection the kernel has for the page, which it wants uniform over
 * the range of a call; a page just mapped has one of its own. */
#define PG_PERM 0x07
enum { P_FRESH, P_NONE, P_R, P_RW, P_RX };

static uint8_t *arena;
static size_t shared_budget;   /* what __libnx_initheap() left out of the heap */
/* What is known of each arena page, in leaves made as the arena fills: it is
 * tens of gigabytes of addresses, nearly all of them never used. */
#define LEAF_PAGES 1024
struct leaf {
	uint32_t src[LEAF_PAGES];      /* pool page behind each arena page */
	uint8_t flags[LEAF_PAGES];
};
static struct leaf **leaves;

static uint8_t flags_at(size_t p)
{
	struct leaf *l = leaves[p / LEAF_PAGES];

	return l ? l->flags[p % LEAF_PAGES] : 0;
}

static uint32_t src_at(size_t p)
{
	struct leaf *l = leaves[p / LEAF_PAGES];

	return l ? l->src[p % LEAF_PAGES] : 0;
}

static void set_flags(size_t p, size_t n, uint8_t flags)
{
	for (; n; p++, n--)
		if (leaves[p / LEAF_PAGES])
			leaves[p / LEAF_PAGES]->flags[p % LEAF_PAGES] = flags;
}

static int set_page(size_t p, uint32_t src, uint8_t flags)
{
	struct leaf **l = &leaves[p / LEAF_PAGES];

	if (!*l && !(*l = calloc(1, sizeof(**l))))
		return -1;
	(*l)->src[p % LEAF_PAGES] = src;
	(*l)->flags[p % LEAF_PAGES] = flags;
	return 0;
}
static uint8_t *pool, *pool_used;
static size_t pool_pages, pool_hint, pool_free;
static Handle self;

/*
 * The code mapping syscalls. On the Switch 2, homebrew runs in a game's
 * process, whose policy has none of them (kaiHEN's JIT.md); kaiHEN's RO, as
 * it is, maps code for it: read and execute, from pages of its heap, at an
 * address it chooses (its JIT commands, which libounce's Jit API uses). The
 * session is the one hbloader hands every NRO, as its "ldr:ro" service
 * override. The rest of the guest's memory is made otherwise: see "the
 * Switch 2's guest memory" below.
 */
#ifdef __SWITCH2__
enum { RO_MAP_JIT_CODE = 65010, RO_UNMAP_JIT_CODE = 65011, RO_RELEASE_JIT_CODE = 65012 };
static Service ro;

static int ro_open(void)
{
	Handle session = smGetServiceOverride(smEncodeName("ldr:ro"));

	if (session == INVALID_HANDLE) {
		host_log("gx: no ldr:ro session from the Homebrew loader: start it from hbmenu\n");
		return -1;
	}
	serviceCreate(&ro, session);
	ro.own_handle = 0;   /* hbloader's: never closed here */
	return 0;
}

extern char _start[];   /* the first instruction of the NRO (libnx's crt0) */

static Result ro_call3(u32 cmd, u64 a, u64 b, u64 c)
{
	const struct {
		u64 pid_placeholder, a, b, c;
	} in = { 0, a, b, c };

	return serviceDispatchIn(&ro, cmd, in, .in_send_pid = true);
}
#else
static int ro_open(void) { return 0; }

static Result code_map(u64 dst, u64 src, u64 len)
{
	return svcMapProcessCodeMemory(self, dst, src, len);
}

static Result code_unmap(u64 dst, u64 src, u64 len)
{
	return svcUnmapProcessCodeMemory(self, dst, src, len);
}

static Result code_permission(u64 addr, u64 len, u32 perm)
{
	return svcSetProcessMemoryPermission(self, addr, len, perm);
}
#endif

/*
 * Where the arena goes. The address space of the process is 512 GB with a
 * Homebrew Loader that asks for 39 bits (64 GB otherwise), but the kernel puts
 * the regions it keeps for the heap, the stacks and its aliases anywhere in
 * it, and things are mapped here and there: no single free run is sure to be
 * large enough for a program like Chromium. So the arena is a window of the
 * address space, the one with the most free addresses in it, and what is not
 * free in the window is reported to the core as holes.
 */
#define MAX_SPANS 64
#define SPAN_MARGIN (16UL << 20)   /* left free around what others mapped */
#define SPAN_MIN (256UL << 20)

static struct span {
	u64 start, end;
} spans[MAX_SPANS];                /* the free runs of the window, in order */
static int span_count;
static u64 window_start, window_end;

/* Lists the free runs of the address space where code memory may go. */
static __attribute__((unused)) void find_spans(void)
{
	enum { ALIAS, HEAP, STACK, ASLR, REGIONS };
	static const InfoType types[REGIONS][2] = {
		{ InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
		{ InfoType_HeapRegionAddress, InfoType_HeapRegionSize },
		{ InfoType_StackRegionAddress, InfoType_StackRegionSize },
		{ InfoType_AslrRegionAddress, InfoType_AslrRegionSize },
	};
	u64 start[REGIONS] = { 0 }, len[REGIONS] = { 0 };
	u64 addr, end;

	for (int i = 0; i < REGIONS; i++) {
		svcGetInfo(&start[i], types[i][0], CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&len[i], types[i][1], CUR_PROCESS_HANDLE, 0);
	}
	addr = start[ASLR];
	end = start[ASLR] + len[ASLR];
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;
		u64 from, to;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		from = addr;
		to = info.addr + info.size < end ? info.addr + info.size : end;
		addr = info.addr + info.size;
		if (info.type != MemType_Unmapped)
			continue;
		/* The free block, cut at each region it runs into. */
		while (from < to) {
			u64 stop = to, next = to, lo, hi;

			for (int i = 0; i < ASLR; i++) {
				if (from >= start[i] && from < start[i] + len[i]) {
					stop = from;              /* inside one: skip it */
					next = start[i] + len[i];
				} else if (start[i] > from && start[i] < stop) {
					stop = start[i];
					next = start[i] + len[i];
				}
			}
			lo = (from + SPAN_MARGIN + 0x1fffff) & ~0x1fffffUL;
			hi = stop > SPAN_MARGIN ? (stop - SPAN_MARGIN) & ~0x1fffffUL : 0;
			if (hi > lo && hi - lo >= SPAN_MIN && span_count < MAX_SPANS) {
				spans[span_count].start = lo;
				spans[span_count].end = hi;
				span_count++;
			}
			from = next > from ? next : to;
		}
	}
}

/* Keeps the window of at most len bytes with the most free addresses. */
static __attribute__((unused)) void choose_window(u64 len)
{
	u64 best = 0, best_start = 0, total = 0;
	int kept = 0;

	for (int i = 0; i < span_count; i++) {
		u64 free_bytes = 0;

		for (int k = i; k < span_count && spans[k].start < spans[i].start + len; k++)
			free_bytes += (spans[k].end < spans[i].start + len ? spans[k].end
									   : spans[i].start + len) -
				      spans[k].start;
		if (free_bytes > best) {
			best = free_bytes;
			best_start = spans[i].start;
		}
	}
	window_start = best_start;
	window_end = best_start;
	for (int i = 0; i < span_count; i++) {
		if (spans[i].start < best_start || spans[i].start >= best_start + len)
			continue;
		spans[kept] = spans[i];
		if (spans[kept].end > best_start + len)
			spans[kept].end = best_start + len;
		window_end = spans[kept].end;
		total += spans[kept].end - spans[kept].start;
		kept++;
	}
	span_count = kept;
	host_log("gx: %lu GB of addresses free in %d runs, between %#lx and %#lx\n",
		 (unsigned long)(total >> 30), span_count, (unsigned long)window_start,
		 (unsigned long)window_end);
	/* Each: a guest wants some large ones in one piece (Chromium's heaps,
	 * 16 to 32 GB, aligned). */
	for (int i = 0; i < span_count; i++)
		host_log("gx:   run %d: %#lx, %lu MB\n", i, (unsigned long)spans[i].start,
			 (unsigned long)((spans[i].end - spans[i].start) >> 20));
}

/* The holes are what lies between the free runs of the window. */
int host_reserved_hole(int index, void **addr, size_t *len)
{
	if (index + 1 >= span_count)
		return 0;
	*addr = (void *)spans[index].end;
	*len = spans[index + 1].start - spans[index].end;
	return 1;
}

#ifndef __SWITCH2__
/* Data and images anywhere in the window. */
void host_arena_window(int kind, uint64_t *start, uint64_t *end)
{
	(void)kind;
	*start = window_start;
	*end = window_end;
}

void *host_reserve(size_t *len)
{
	size_t size = 0, kept = HEAP_KEPT;
	void *addr;

	if (ro_open())
		return NULL;
	find_spans();
	choose_window(*len);
	if (!span_count)
		return NULL;
	/* So that libnx maps nothing of its own where the guest will be. */
	virtmemLock();
	for (int i = 0; i < span_count; i++)
		virtmemAddReservation((void *)spans[i].start, spans[i].end - spans[i].start);
	virtmemUnlock();
	addr = (void *)window_start;
	*len = window_end - window_start;
	arena = addr;
	leaves = calloc(*len / GX_PAGE / LEAF_PAGES + 1, sizeof(*leaves));

	/* The pool is all the heap but what the host keeps for itself, by
	 * count: what the heap has not handed out yet, less what is kept. Not
	 * by asking for pool and kept at once, as before, nor by asking for
	 * what is kept after the pool: newlib's malloc refuses 2 GB or more
	 * (which held the pool to 1648 MB when the heap had 1940 for it), and
	 * says yes to sizes it does not have. */
	{
		extern char *fake_heap_start, *fake_heap_end;
		struct mallinfo mi = mallinfo();
		size_t heap = fake_heap_end - fake_heap_start;
		size_t free_now = heap > mi.uordblks ? heap - mi.uordblks : 0;

		if (free_now < kept + POOL_WORTH_IT)
			kept = HEAP_KEPT_SMALL;
		size = free_now > kept ? (free_now - kept) & ~((16UL << 20) - 1) : 0;
		if (size > POOL_MAX)
			size = POOL_MAX;
		for (; size >= (32UL << 20) && !pool; size -= 16UL << 20)
			pool = memalign(GX_PAGE, size);
		if (pool)
			size += 16UL << 20;   /* the loop went one step past it */
	}
	if (!leaves || !pool) {
		extern char *fake_heap_start, *fake_heap_end;

		host_log("gx: not enough memory for the guest (heap %lu MB at %p, %lu MB of it in use)\n",
			 (unsigned long)((fake_heap_end - fake_heap_start) >> 20), fake_heap_start,
			 (unsigned long)(mallinfo().uordblks >> 20));
		return NULL;
	}
	pool_pages = pool_free = size / GX_PAGE;
	pool_used = calloc(pool_pages, 1);
	if (!pool_used)
		return NULL;
	self = envGetOwnProcessHandle();
	{
		extern char *fake_heap_start, *fake_heap_end;
		struct mallinfo mi = mallinfo();

		host_log("gx: %lu MB for the guest, %lu MB for shared memory (heap %lu MB, "
			 "%lu MB of it in use; pool at %p, heap at %p)\n",
			 (unsigned long)(size >> 20), (unsigned long)(shared_budget >> 20),
			 (unsigned long)((fake_heap_end - fake_heap_start) >> 20),
			 (unsigned long)(mi.uordblks >> 20), pool, fake_heap_start);
	}
	return addr;
}
#endif

static size_t page_of(void *addr) { return ((uint8_t *)addr - arena) / GX_PAGE; }

/* Finds free pool pages, n at most and in one piece. Large pieces come from
 * the top of the pool, at places that are multiples of their usual size, and
 * small ones from the bottom: memory that is given back in pieces of every
 * size otherwise leaves the pool, and with it the heap it is made of, cut
 * into thousands of runs the kernel keeps a record of each. */
#define POOL_LARGE 64   /* pages: the unit data is committed by (gmem.c) */

static size_t pool_take(size_t n, size_t *first)
{
	if (n >= POOL_LARGE && n <= pool_pages) {
		/* All of it in one run, the highest there is; in pieces as for
		 * small ones if the pool has no such run left. */
		for (size_t p = (pool_pages - n) & ~(size_t)(POOL_LARGE - 1);; p -= POOL_LARGE) {
			if (!pool_used[p] && !pool_used[p + n - 1] && !memchr(&pool_used[p], 1, n)) {
				memset(&pool_used[p], 1, n);
				pool_free -= n;
				*first = p;
				return n;
			}
			if (p < POOL_LARGE)
				break;
		}
	}
	/* A small piece: the lowest run that holds all of it. Taking whatever
	 * came first, a page here and three there, made one mapping of every
	 * crumb: a browser had 1300 of them after a while, two records each. */
	while (pool_hint < pool_pages && pool_used[pool_hint])
		pool_hint++;
	for (size_t p = pool_hint; p + n <= pool_pages;) {
		const uint8_t *used = memchr(&pool_used[p], 1, n);

		if (!used) {
			memset(&pool_used[p], 1, n);
			pool_free -= n;
			*first = p;
			return n;
		}
		/* On to the next free page after what is in the way. */
		p = used - pool_used + 1;
		while (p < pool_pages && pool_used[p])
			p++;
	}
	/* No such run: in pieces, lowest first. */
	for (size_t p = pool_hint; p < pool_pages; p++) {
		size_t run = 0;

		if (pool_used[p])
			continue;
		while (run < n && p + run < pool_pages && !pool_used[p + run])
			run++;
		memset(&pool_used[p], 1, run);
		pool_free -= run;
		*first = p;
		return run;
	}
	return 0;
}

static void pool_give(size_t first, size_t n)
{
	memset(&pool_used[first], 0, n);
	pool_free += n;
	if (first < pool_hint)
		pool_hint = first;
}

/* The pages from p on that share flags and are backed by consecutive pool
 * pages, n at most: what one call to the kernel can cover. */
static size_t run_of(size_t p, size_t n)
{
	size_t run = 1;

	while (run < n && flags_at(p + run) == flags_at(p) &&
	       src_at(p + run) == src_at(p) + run)
		run++;
	return run;
}

/* The kernel's records of this process, as last counted (report_kernel_use()).
 * Past about ten thousand, the kernel stops serving the process: it cannot
 * even be told so, the calls to the SD card being the first to fail. Refusing
 * memory before that at least ends in a message. */
static volatile unsigned long kernel_blocks;
#define KERNEL_BLOCKS_MAX 8500

struct kernel_use {
	unsigned long blocks, code, shared, heap;
	/* The guest's, by size (up to 16 KB, 256 KB, 2 MB, and above) and by
	 * what may be done with them (nothing, read, write, run). */
	unsigned long sizes[4], perms[4];
};

static struct kernel_use count_kernel_use(void)
{
	struct kernel_use use = { 0 };
	u64 addr = 0, end = 0, size = 0;

	svcGetInfo(&addr, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&size, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0);
	end = addr + size;
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		addr = info.addr + info.size;
		if (info.type == MemType_Unmapped || info.type == MemType_Reserved)
			continue;
		use.blocks++;
		if (info.type == MemType_ModuleCodeStatic || info.type == MemType_ModuleCodeMutable) {
			use.code++;
			use.sizes[info.size <= 0x4000 ? 0 : info.size <= 0x40000 ? 1 : info.size <= 0x200000 ? 2 : 3]++;
			use.perms[(info.perm & Perm_X) ? 3 : (info.perm & Perm_W) ? 2 : (info.perm & Perm_R) ? 1 : 0]++;
		} else if (info.type == MemType_SharedMem)
			use.shared++;
		else if (info.type == MemType_Heap)
			use.heap++;
	}
	kernel_blocks = use.blocks;
	return use;
}

/* Whether the records are running out. Between counts kernel_blocks only goes
 * up, with every piece committed, also when it was soon given back: thousands
 * a second while a list scrolls. So they are counted before saying so. */
static int records_short(void)
{
	static int said;

	if (kernel_blocks <= KERNEL_BLOCKS_MAX || count_kernel_use().blocks <= KERNEL_BLOCKS_MAX)
		return 0;
	if (!said++)
		host_log("gx: the kernel is short of memory records (%lu): no more memory "
			 "for the guest\n", kernel_blocks);
	return 1;
}

#ifndef __SWITCH2__
static int unmap_pages(size_t p, size_t n)
{
	while (n) {
		size_t run;
		Result rc;

		if (!(flags_at(p) & PG_MAPPED)) {
			p++;
			n--;
			continue;
		}
		run = run_of(p, n);
		rc = code_unmap((u64)(arena + p * GX_PAGE),
					       (u64)(pool + (u64)src_at(p) * GX_PAGE),
					       run * GX_PAGE);
		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", arena + p * GX_PAGE, rc);
			return -1;
		}
		pool_give(src_at(p), run);
		set_flags(p, run, 0);
		p += run;
		n -= run;
	}
	return 0;
}

static int set_protection(size_t p, size_t n, int prot)
{
	int write = prot & GX_PROT_WRITE, exec = prot & GX_PROT_EXEC;
	u32 perm = write ? Perm_Rw : exec ? Perm_Rx : (prot & GX_PROT_READ) ? Perm_R : Perm_None;
	uint8_t code = write ? P_RW : exec ? P_RX : (prot & GX_PROT_READ) ? P_R : P_NONE;

	if (write && exec)
		return -1;
	while (n) {
		size_t run = run_of(p, n);
		u64 addr = (u64)(arena + p * GX_PAGE), len = run * GX_PAGE;
		u64 src = (u64)(pool + (u64)src_at(p) * GX_PAGE);
		Result rc;

		if (!(flags_at(p) & PG_MAPPED))
			return -1;
		if ((flags_at(p) & PG_PERM) == code) {
			rc = 0;
		} else if (!(flags_at(p) & PG_DATA)) {
			rc = code_permission(addr, len, perm);
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | (write ? PG_DATA : 0) | code);
		} else if (!exec) {
			rc = svcSetMemoryPermission((void *)addr, len, perm);
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | PG_DATA | code);
		} else {
			/* Data to code: only a fresh mapping is code again. What
			 * was just written there (a compiler's code) goes to
			 * memory first, out of the data cache, whatever the
			 * kernel does to the caches when it maps the pages again;
			 * and the instruction cache forgets the range after. A
			 * page of code just compiled was once run as if it held
			 * zeroes (an undefined instruction, in a page that was
			 * mapped and executable). */
			if (exec)
				armDCacheFlush((void *)addr, len);
			rc = code_unmap(addr, src, len);
			if (R_SUCCEEDED(rc))
				rc = code_map(addr, src, len);
			if (R_SUCCEEDED(rc)) {
				set_flags(p, run, PG_MAPPED | P_FRESH);
				rc = code_permission(addr, len, perm);
			}
			if (R_SUCCEEDED(rc)) {
				set_flags(p, run, PG_MAPPED | code);
				if (exec)
					armICacheInvalidate((void *)addr, len);
			}
		}
		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot,
				 (void *)addr, (unsigned long)len, rc);
			return -1;
		}
		p += run;
		n -= run;
	}
	return 0;
}

int host_commit(void *addr, size_t len, int prot)
{
	size_t first = page_of(addr), n = len / GX_PAGE, done = 0;
	int ret = 0;

	if (records_short())
		return -1;
	mutexLock(&mem_lock);
	if (n > pool_free) {
		ran_out = 1;
		host_log("gx: out of guest memory (%lu KB asked, %lu KB left)\n",
			 (unsigned long)(len >> 10), (unsigned long)(pool_free * 4));
		ret = -1;
	}
	while (!ret && done < n) {
		size_t src = 0, run = pool_take(n - done, &src);
		Result rc;

		/* The pool is ordinary memory until it is mapped: zero it here. */
		memset(pool + src * GX_PAGE, 0, run * GX_PAGE);
		rc = code_map((u64)addr + done * GX_PAGE,
					     (u64)(pool + src * GX_PAGE), run * GX_PAGE);
		if (R_FAILED(rc)) {
			MemoryInfo si = { 0 }, di = { 0 };
			u32 pi;

			/* What the kernel says of both ends: their state is what it
			 * refuses (0xd401). */
			svcQueryMemory(&si, &pi, (u64)(pool + src * GX_PAGE));
			svcQueryMemory(&di, &pi, (u64)addr + done * GX_PAGE);
			host_log("gx: map of %p failed (%#x): %lu KB from pool page %lu of %lu; source type %#x "
				 "attr %#x perm %#x %#lx+%#lx, destination type %#x %#lx+%#lx\n",
				 (uint8_t *)addr + done * GX_PAGE, rc, (unsigned long)(run * 4),
				 (unsigned long)src, (unsigned long)pool_pages, si.type, si.attr, si.perm,
				 (unsigned long)si.addr, (unsigned long)si.size, di.type,
				 (unsigned long)di.addr, (unsigned long)di.size);
			/* Pages of the pool the kernel will not map (an attribute
			 * left on them: memset() could write them, so they are
			 * there) are set aside for good, and others taken: a browser
			 * died of it, unable to make a thread. Not if the fault is
			 * the destination's. */
			static int set_aside;

			if ((si.type != MemType_Heap || si.attr || si.perm != Perm_Rw) && set_aside < 64) {
				set_aside++;
				host_log("gx: %lu KB of the pool set aside\n", (unsigned long)(run * 4));
				continue;
			}
			pool_give(src, run);
			ret = -1;
			break;
		}
		for (size_t i = 0; i < run; i++) {
			set_page(first + done + i, src + i, PG_MAPPED | P_FRESH);
		}
		/* Two more records for the kernel, until they are next counted:
		 * the guard at the top looks at this number. */
		kernel_blocks += 2;
		done += run;
	}
	if (!ret)
		ret = set_protection(first, n, prot);
	if (ret)
		unmap_pages(first, done);
	mutexUnlock(&mem_lock);
	return ret;
}

int host_protect(void *addr, size_t len, int prot)
{
	int ret;

	mutexLock(&mem_lock);
	ret = set_protection(page_of(addr), len / GX_PAGE, prot);
	mutexUnlock(&mem_lock);
	return ret;
}

/* Short: less than a quarter of the pool left. A browser's pages come and go
 * by hundreds of megabytes (a game of a page, then another site in the same
 * tab, ran out of the 1.6 GB). */
int host_memory_low(void)
{
	return pool_free < pool_pages / 4;
}

int host_decommit(void *addr, size_t len)
{
	int ret;

	mutexLock(&mem_lock);
	ret = unmap_pages(page_of(addr), len / GX_PAGE);
	mutexUnlock(&mem_lock);
	return ret;
}
#else
/* ---------- the Switch 2's guest memory ----------
 *
 * With kaiHEN as it is, without the code mapping syscalls (see above), from
 * what a game's process may do:
 * - Data (the guest's anonymous memory: nearly all of it) is in the alias
 *   region, 128 GB: svcMapPhysicalMemory puts fresh memory at an address of
 *   ours, read and write, and svcSetMemoryPermission makes it read-only or
 *   inaccessible. The memory is what the process has not claimed: the heap
 *   is made small for it (__libnx_initheap()).
 * - Images (the files mapped with their code: programs and libraries, whose
 *   code and data must be next to each other) are in part of the stack
 *   region, 2 GB, its rest left to the threads' stacks, out of a pool of the
 *   heap: their data by svcMapMemory (read and write; that memory takes no
 *   other protection, and is left writable when made read-only), their code
 *   by RO's MapJitCode (read and execute). Data becomes code by being
 *   unmapped and mapped as code from the same pages of the pool, which keep
 *   what was written.
 * Code anywhere else, and memory that is writable and executable by turns,
 * cannot be: programs run without their compilers (DEFAULT_COMMAND).
 */
#define DATA_WINDOW (32UL << 30)      /* of the alias region, at most: every page of it is looked at */
#define IMAGE_WINDOW (1280UL << 20)   /* of the stack region, at most */
#define STACKS_LEFT (640UL << 20)     /* of it, for the threads' stacks */
#define IMAGE_POOL (768UL << 20)      /* of the heap, behind the images */
#define PHYSICAL_LOW (768UL << 20)    /* memory left that is short */

static u64 alias_lo, alias_hi, image_lo, image_hi;

static int in_alias(u64 addr, u64 len)
{
	return addr >= alias_lo && addr < alias_hi && len <= alias_hi - addr;
}

static u64 arena_addr(size_t p) { return (u64)(arena + p * GX_PAGE); }
static u64 pool_addr(size_t src) { return (u64)(pool + (u64)src * GX_PAGE); }

static u32 kernel_perm(int prot)
{
	return (prot & GX_PROT_WRITE) ? Perm_Rw : (prot & GX_PROT_READ) ? Perm_R : Perm_None;
}

/* What RO mapped as code for us: it unmaps a mapping only whole. At most 512
 * (RO's own limit for a session). */
#define MAX_JIT 512
static struct {
	size_t p, n, src;
} jit[MAX_JIT];
static int jit_count, jit_peak;

static Result jit_map(size_t p, size_t n, size_t src)
{
	Result rc;

	if (jit_count >= MAX_JIT)
		return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
	rc = ro_call3(RO_MAP_JIT_CODE, arena_addr(p), pool_addr(src), n * GX_PAGE);
	if (R_SUCCEEDED(rc)) {
		jit[jit_count].p = p;
		jit[jit_count].n = n;
		jit[jit_count].src = src;
		if (++jit_count > jit_peak)
			jit_peak = jit_count;
		armICacheInvalidate((void *)arena_addr(p), n * GX_PAGE);
	}
	return rc;
}

/* Unmaps the code of [p, p + n): the mappings that touch it, and what of them
 * is outside is mapped again. */
static Result jit_unmap(size_t p, size_t n)
{
	for (int i = 0; i < jit_count;) {
		size_t ep = jit[i].p, en = jit[i].n, es = jit[i].src;
		Result rc;

		if (ep + en <= p || p + n <= ep) {
			i++;
			continue;
		}
		rc = ro_call3(RO_UNMAP_JIT_CODE, arena_addr(ep), pool_addr(es), en * GX_PAGE);
		if (R_FAILED(rc))
			return rc;
		jit[i] = jit[--jit_count];
		if (ep < p && R_FAILED(rc = jit_map(ep, p - ep, es)))
			return rc;
		if (ep + en > p + n && R_FAILED(rc = jit_map(p + n, ep + en - (p + n), es + (p + n - ep))))
			return rc;
	}
	return 0;
}

/* ... the images: in the stack region, from the pool. */
static int image_unmap(size_t p, size_t n)
{
	while (n) {
		size_t run;
		Result rc;

		if (!(flags_at(p) & PG_MAPPED)) {
			p++;
			n--;
			continue;
		}
		run = run_of(p, n);
		rc = (flags_at(p) & PG_DATA) ? svcUnmapMemory((void *)arena_addr(p), (void *)pool_addr(src_at(p)),
							      run * GX_PAGE)
					     : jit_unmap(p, run);
		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", (void *)arena_addr(p), rc);
			return -1;
		}
		pool_give(src_at(p), run);
		set_flags(p, run, 0);
		p += run;
		n -= run;
	}
	return 0;
}

static int image_protect(size_t p, size_t n, int prot)
{
	int exec = prot & GX_PROT_EXEC;

	if (exec && (prot & GX_PROT_WRITE))
		return -1;
	while (n) {
		size_t run;
		u64 addr = arena_addr(p), len;
		Result rc = 0;

		if (!(flags_at(p) & PG_MAPPED))
			return -1;
		run = run_of(p, n);
		len = run * GX_PAGE;
		if (exec && (flags_at(p) & PG_DATA)) {
			/* Data to code: what was written goes to memory first. */
			armDCacheFlush((void *)addr, len);
			rc = svcUnmapMemory((void *)addr, (void *)pool_addr(src_at(p)), len);
			if (R_SUCCEEDED(rc))
				rc = jit_map(p, run, src_at(p));
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | P_RX);
		} else if (!exec && !(flags_at(p) & PG_DATA)) {
			/* Code to data. */
			rc = jit_unmap(p, run);
			if (R_SUCCEEDED(rc))
				rc = svcMapMemory((void *)addr, (void *)pool_addr(src_at(p)), len);
			if (R_SUCCEEDED(rc))
				set_flags(p, run, PG_MAPPED | PG_DATA | P_RW);
		}
		/* Otherwise as it is: data read and write, code read and execute. */
		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, (void *)addr,
				 (unsigned long)len, rc);
			return -1;
		}
		p += run;
		n -= run;
	}
	return 0;
}

static int image_commit(void *addr, size_t len, int prot)
{
	size_t first = page_of(addr), n = len / GX_PAGE, done = 0;
	int exec = prot & GX_PROT_EXEC;

	if (n > pool_free) {
		ran_out = 1;
		host_log("gx: out of memory for programs and libraries (%lu KB asked, %lu KB left)\n",
			 (unsigned long)(len >> 10), (unsigned long)(pool_free * 4));
		return -1;
	}
	if (exec && (prot & GX_PROT_WRITE))
		return -1;
	while (done < n) {
		size_t src = 0, run = pool_take(n - done, &src);
		Result rc;

		if (!run)
			break;
		/* The pool is ordinary memory until it is mapped: zero it here. */
		memset(pool + src * GX_PAGE, 0, run * GX_PAGE);
		if (exec) {
			armDCacheFlush(pool + src * GX_PAGE, run * GX_PAGE);
			rc = jit_map(first + done, run, src);
		} else {
			rc = svcMapMemory((uint8_t *)addr + done * GX_PAGE, pool + src * GX_PAGE, run * GX_PAGE);
		}
		if (R_FAILED(rc)) {
			host_log("gx: map of %p failed (%#x): %lu KB as %s\n", (uint8_t *)addr + done * GX_PAGE, rc,
				 (unsigned long)(run * 4), exec ? "code" : "data");
			pool_give(src, run);
			break;
		}
		for (size_t i = 0; i < run; i++)
			set_page(first + done + i, src + i, PG_MAPPED | (exec ? P_RX : PG_DATA | P_RW));
		kernel_blocks += 2;
		done += run;
	}
	if (done < n) {
		image_unmap(first, done);
		return -1;
	}
	return 0;
}

/* ... the data: in the alias region, fresh memory. */
static int data_commit(void *addr, size_t len, int prot)
{
	Result rc;

	if (prot & GX_PROT_EXEC) {
		static int said;

		if (!said++)
			host_log("gx: code asked for among data at %p: there is none outside the images here\n", addr);
		return -1;
	}
	rc = svcMapPhysicalMemory(addr, len);
	if (R_FAILED(rc)) {
		u64 total = 0, used = 0;

		svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		ran_out = 1;
		host_log("gx: out of guest memory (%#x): %lu KB asked, %lu MB left\n", rc,
			 (unsigned long)(len >> 10), (unsigned long)((total - used) >> 20));
		return -1;
	}
	/* The kernel does not clear it: pages let go of come back with what was in
	 * them, and programs count on zeroes. Looking at the ends of the block
	 * only, some went by unseen and the program crashed, now and then. */
	memset(addr, 0, len);
	if (kernel_perm(prot) != Perm_Rw &&
	    R_FAILED(rc = svcSetMemoryPermission(addr, len, kernel_perm(prot)))) {
		host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, addr, (unsigned long)len, rc);
		svcUnmapPhysicalMemory(addr, len);
		return -1;
	}
	kernel_blocks += 1;
	return 0;
}

void host_arena_window(int kind, uint64_t *start, uint64_t *end)
{
	*start = kind == GX_ARENA_IMAGES ? image_lo : alias_lo;
	*end = kind == GX_ARENA_IMAGES ? image_hi : alias_hi;
}

/* The largest free run of [start, start + size), 2 MB aligned, less margin at
 * each end; its length, 0 if none. All that is free, in any run, in total. */
static u64 largest_free(u64 start, u64 size, u64 margin, u64 *out, u64 *total)
{
	u64 addr = start, end = start + size, best = 0;

	*total = 0;
	while (addr < end) {
		MemoryInfo info;
		u32 page_info;

		if (R_FAILED(svcQueryMemory(&info, &page_info, addr)) || !info.size)
			break;
		if (info.type == MemType_Unmapped) {
			u64 lo = ((info.addr < start ? start : info.addr) + margin + 0x1fffff) & ~0x1fffffUL;
			u64 hi_end = info.addr + info.size < end ? info.addr + info.size : end;
			u64 hi = hi_end > margin ? (hi_end - margin) & ~0x1fffffUL : 0;

			*total += hi > lo ? hi - lo : 0;
			if (hi > lo && hi - lo > best) {
				best = hi - lo;
				*out = lo;
			}
		}
		addr = info.addr + info.size;
	}
	return best;
}

/* Memory below 4 GB for the guest: heap pages that RO maps there too, as data
 * of an image. What a process may map itself goes in the alias and stack
 * regions, which are at random in 512 GB; RO maps anywhere that is free. */
void *host_low_reserve(size_t *len)
{
	u64 aslr = 0, at = 0, free_run, total;
	KaihenJitImageRange range = { .size = LOW_SIZE, .permission = Perm_Rw };
	void *source;
	Result rc;

	svcGetInfo(&aslr, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0);
	virtmemLock();
	free_run = aslr < (1UL << 32) ? largest_free(aslr, (1UL << 32) - aslr, 0x200000, &at, &total) : 0;
	host_log("gx: addresses start at %#lx; largest free run below 4 GB: %lu MB at %#lx\n",
		 (unsigned long)aslr, (unsigned long)(free_run >> 20), (unsigned long)at);
	if (free_run < LOW_SIZE) {
		virtmemUnlock();
		host_log("gx: no room below 4 GB for the runtime's objects (%lu MB needed)\n", LOW_SIZE >> 20);
		return NULL;
	}
	source = memalign(0x200000, LOW_SIZE);
	if (!source) {
		virtmemUnlock();
		host_log("gx: no memory for the runtime's objects (%lu MB)\n", LOW_SIZE >> 20);
		return NULL;
	}
	virtmemAddReservation((void *)at, LOW_SIZE);
	virtmemUnlock();
	rc = kaihenMapJitImage((void *)at, source, LOW_SIZE, &range, 1);
	if (R_FAILED(rc)) {
		host_log("gx: kaiHEN refused to map %lu MB at %#lx (%#x)\n", LOW_SIZE >> 20,
			 (unsigned long)at, rc);
		return NULL;
	}
	*len = LOW_SIZE;
	return (void *)at;
}

/* The window of the images in the stack region, taken before any thread is
 * made (main()): libnx puts each thread's stack anywhere in that region, and
 * after dozens of them no run of a gigabyte was left (seen). libnx keeps
 * clear of it after. What there is before is anywhere too, so the largest run
 * varies from one start to the next (926 MB seen): it is taken whole when the
 * others are room enough for the stacks. */
static u64 images_run, stacks_free;   /* the largest run, and all; for the log */

static void images_reserve(void)
{
	u64 stack = 0, stack_size = 0, size;

	if (image_hi)
		return;
	svcGetInfo(&stack, InfoType_StackRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&stack_size, InfoType_StackRegionSize, CUR_PROCESS_HANDLE, 0);
	images_run = largest_free(stack, stack_size, 0, &image_lo, &stacks_free);
	size = stacks_free > STACKS_LEFT ? stacks_free - STACKS_LEFT : 0;
	if (size > images_run)
		size = images_run;
	if (size > IMAGE_WINDOW)
		size = IMAGE_WINDOW;
	if (size < (256UL << 20))
		return;
	image_hi = image_lo + size;
	virtmemLock();
	virtmemAddReservation((void *)image_lo, size);
	virtmemUnlock();
}

void *host_reserve(size_t *len)
{
	u64 alias = 0, alias_size = 0, run, total, size;

	if (ro_open())
		return NULL;
	svcGetInfo(&alias, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&alias_size, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
	images_reserve();
	run = largest_free(alias, alias_size, SPAN_MARGIN, &alias_lo, &total);
	alias_hi = alias_lo + (run < DATA_WINDOW ? run : DATA_WINDOW);
	if (!image_hi || run < (4UL << 30)) {
		host_log("gx: no room for the guest: %lu MB of the stack region free, %lu MB of it in one run "
			 "(%lu MB are kept for the threads' stacks), %lu MB of the alias region\n",
			 (unsigned long)(stacks_free >> 20), (unsigned long)(images_run >> 20),
			 (unsigned long)(STACKS_LEFT >> 20),
			 (unsigned long)(run >> 20));
		return NULL;
	}
	/* The window: both, and what is between them is a hole. */
	span_count = 2;
	spans[image_lo < alias_lo ? 0 : 1] = (struct span){ image_lo, image_hi };
	spans[image_lo < alias_lo ? 1 : 0] = (struct span){ alias_lo, alias_hi };
	window_start = spans[0].start;
	window_end = spans[1].end;
	if (window_end - window_start > *len) {
		host_log("gx: the stack and alias regions are %lu GB apart, more than the arena's %lu GB\n",
			 (unsigned long)((window_end - window_start) >> 30), (unsigned long)(*len >> 30));
		return NULL;
	}
	virtmemLock();
	virtmemAddReservation((void *)alias_lo, alias_hi - alias_lo);
	virtmemUnlock();
	arena = (uint8_t *)window_start;
	*len = window_end - window_start;
	leaves = calloc(*len / GX_PAGE / LEAF_PAGES + 1, sizeof(*leaves));

	/* The pool behind the images. */
	for (size = IMAGE_POOL; size >= (256UL << 20) && !pool; size -= 64UL << 20)
		pool = memalign(GX_PAGE, size);
	if (pool)
		size += 64UL << 20;   /* the loop went one step past it */
	if (!leaves || !pool) {
		host_log("gx: not enough memory for programs and libraries\n");
		return NULL;
	}
	pool_pages = pool_free = size / GX_PAGE;
	pool_used = calloc(pool_pages, 1);
	if (!pool_used)
		return NULL;
	self = envGetOwnProcessHandle();
	{
		extern char *fake_heap_start, *fake_heap_end;
		u64 total = 0, used = 0;

		svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		host_log("gx: data at %#lx, %lu GB of addresses, %lu MB of memory; programs and libraries "
			 "at %#lx, %lu MB of addresses of %lu MB free, %lu MB of memory; heap %lu MB\n",
			 (unsigned long)alias_lo, (unsigned long)((alias_hi - alias_lo) >> 30),
			 (unsigned long)((total - used) >> 20), (unsigned long)image_lo,
			 (unsigned long)((image_hi - image_lo) >> 20), (unsigned long)(stacks_free >> 20),
			 (unsigned long)(size >> 20), (unsigned long)((fake_heap_end - fake_heap_start) >> 20));
	}
	return arena;
}

int host_commit(void *addr, size_t len, int prot)
{
	int ret;

	if (records_short())
		return -1;
	mutexLock(&mem_lock);
	ret = in_alias((u64)addr, len) ? data_commit(addr, len, prot) : image_commit(addr, len, prot);
	mutexUnlock(&mem_lock);
	return ret;
}

int host_protect(void *addr, size_t len, int prot)
{
	int ret = 0;

	mutexLock(&mem_lock);
	if (in_alias((u64)addr, len)) {
		Result rc = (prot & GX_PROT_EXEC) ? MAKERESULT(Module_Libnx, LibnxError_BadInput)
						  : svcSetMemoryPermission(addr, len, kernel_perm(prot));

		if (R_FAILED(rc)) {
			host_log("gx: protection %d of %p+%#lx failed (%#x)\n", prot, addr, (unsigned long)len, rc);
			ret = -1;
		}
	} else {
		ret = image_protect(page_of(addr), len / GX_PAGE, prot);
	}
	mutexUnlock(&mem_lock);
	return ret;
}

/* Short: little memory left that the process has not claimed, or a pool of
 * images nearly full. */
int host_memory_low(void)
{
	u64 total = 0, used = 0;

	svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
	svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
	return total - used < PHYSICAL_LOW || pool_free < pool_pages / 8;
}

int host_decommit(void *addr, size_t len)
{
	int ret = 0;

	mutexLock(&mem_lock);
	if (in_alias((u64)addr, len)) {
		Result rc = svcUnmapPhysicalMemory(addr, len);

		if (R_FAILED(rc)) {
			host_log("gx: unmap of %p failed (%#x)\n", addr, rc);
			ret = -1;
		}
	} else {
		ret = image_unmap(page_of(addr), len / GX_PAGE);
	}
	mutexUnlock(&mem_lock);
	return ret;
}
#endif

/*
 * Shared memory is the kernel's, the one kind of memory it maps at several
 * addresses of a process. It does not come out of the heap but out of what
 * the process has not claimed, and the Homebrew Menu claims everything for
 * the heap: __libnx_initheap() below gives some back.
 */
#define MAX_SHARED_HANDLES 512
static Handle shared_handles[MAX_SHARED_HANDLES];

/* The kernel has 80 shared memory objects for the whole console, and the
 * system uses some: Chromium alone makes fifty small ones. */
size_t host_shared_chunk(void) { return 16UL << 20; }

int host_shared_new(size_t len)
{
	int slot = -1;

	if (!shared_budget)
		return -1;
	mutexLock(&mem_lock);
	for (int i = 0; i < MAX_SHARED_HANDLES && slot < 0; i++)
		if (!shared_handles[i])
			slot = i;
	if (slot >= 0) {
		Result rc = svcCreateSharedMemory(&shared_handles[slot], len, Perm_Rw, Perm_Rw);

		if (R_FAILED(rc)) {
			host_log("gx: no shared memory of %lu KB (%#x)\n", (unsigned long)(len >> 10), rc);
			shared_handles[slot] = 0;
			slot = -1;
		}
	}
	mutexUnlock(&mem_lock);
	return slot;
}

int host_shared_map(int handle, void *addr, size_t len, int prot)
{
	Result rc;

	/* Always as it was created: the kernel refuses its owner any other
	 * permission, so a read-only view is only read-only by convention.
	 * Under the lock like every change to the address space: the console
	 * has been seen to fail to draw (twice, in runs that mapped shared
	 * memory) and it only draws with this lock held. */
	mutexLock(&mem_lock);
	rc = svcMapSharedMemory(shared_handles[handle], addr, len, Perm_Rw);
	mutexUnlock(&mem_lock);

	if (R_FAILED(rc))
		host_log("gx: cannot map shared memory at %p (%#x)\n", addr, rc);
	return R_FAILED(rc) ? -1 : 0;
}

void host_shared_unmap(int handle, void *addr, size_t len)
{
	mutexLock(&mem_lock);
	svcUnmapSharedMemory(shared_handles[handle], addr, len);
	mutexUnlock(&mem_lock);
}

void host_shared_free(int handle)
{
	svcCloseHandle(shared_handles[handle]);
	shared_handles[handle] = 0;
}

/* Replaces libnx's: the heap the Homebrew Menu hands over is all the memory
 * there is, and its top goes back to the system for shared memory. Leaving
 * through the Homebrew Menu is no longer possible after that (it believes the
 * heap is whole), which is why gx ends the process; on the Switch 2 it makes
 * the heap whole again first (hand_back()). */
#define SHARED_BUDGET (384UL << 20)
#ifdef __SWITCH2__
static u64 heap_whole;            /* what svcSetHeapSize() had been given; 0: not changed */
static u64 threads_free_before;   /* how many more the process could have had */
/* None on the Switch 2: the game's process homebrew runs in may not create
 * shared memory (no svcCreateSharedMemory in its policy, nor in RO's or
 * HEN's), so shared files get one copy each (gmem.c, alloc_shared()
 * failing). The heap is HOST_HEAP: the rest is the guest's. (A video of 4K
 * that FFmpeg decodes takes up to 800 MB, 25 for each picture.) */
#define HEAP_WORTH_SHARING (~0UL)
#define HOST_HEAP (LOW_SIZE + (3072UL << 20))
#else
#define HEAP_WORTH_SHARING (1UL << 30)
#endif

void __libnx_initheap(void)
{
	extern char *fake_heap_start, *fake_heap_end;
	u64 region = 0, total;
	void *addr = NULL;
	size_t size;

	if (envHasHeapOverride()) {
		addr = envGetHeapOverrideAddr();
		size = envGetHeapOverrideSize();
		svcGetInfo(&region, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
		total = (u64)addr + size - region;
#ifdef __SWITCH2__
		/* The host keeps HOST_HEAP (its own memory, the GPU's, the pool
		 * of the images: host_reserve()); the rest goes back, for the
		 * guest's data, which svcMapPhysicalMemory takes from what the
		 * process has not claimed. */
		if (size > HOST_HEAP && region && region <= (u64)addr && !(total & 0x1fffff)) {
			u64 out = (size - HOST_HEAP) & ~0x1fffffUL;
			void *base;

			if (R_SUCCEEDED(svcSetHeapSize(&base, total - out))) {
				size -= out;
				heap_whole = total;
			}
		}
		svcGetInfo(&threads_free_before, InfoType_FreeThreadCount, CUR_PROCESS_HANDLE, 0);
#else
		/* Only when the numbers are what a heap looks like. */
		if (size >= HEAP_WORTH_SHARING && region && region <= (u64)addr &&
		    !(total & 0x1fffff)) {
			void *base;

			if (R_SUCCEEDED(svcSetHeapSize(&base, total - SHARED_BUDGET))) {
				size -= SHARED_BUDGET;
				shared_budget = SHARED_BUDGET;
			}
		}
#endif
	} else {
		u64 available = 0, used = 0;

		svcGetInfo(&available, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
		svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
		size = available > used + 0x200000 ? (available - used - 0x200000) & ~0x1fffffUL : 0;
		if (size >= HEAP_WORTH_SHARING) {
			size -= SHARED_BUDGET;
			shared_budget = SHARED_BUDGET;
		}
		if (!size)
			size = 0x2000000 * 16;
		if (R_FAILED(svcSetHeapSize(&addr, size)))
			diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
	}
	fake_heap_start = addr;
	fake_heap_end = (char *)addr + size;
}

void host_flush_icache(void *addr, size_t len)
{
	/* The kernel flushes the instruction cache when it makes pages
	 * executable, which is the only way code appears here. */
}

/* ---------- threads ---------- */

struct start {
	Thread thread;         /* first: threadGetSelf() of the thread finds this */
	void (*fn)(void *);
	void *arg;
	struct start *next;    /* among the threads that ended */
};

/* A thread cannot give back its own stack and its record in the kernel; the
 * ones that ended wait here for another thread to do it. A browser playing a
 * video goes through hundreds of short-lived threads, a megabyte of stack
 * each, and the kernel counts the threads a process may have. */
static struct start *ended;
static Mutex ended_lock;

static void forget_thread(Handle handle);

static void bury_threads(void)
{
	struct start *s;

	mutexLock(&ended_lock);
	s = ended;
	ended = NULL;
	mutexUnlock(&ended_lock);
	while (s) {
		struct start *next = s->next;

		/* It is on its way out, if not out already. */
		threadWaitForExit(&s->thread);
		forget_thread(s->thread.handle);
		threadClose(&s->thread);
		free(s);
		s = next;
	}
}

static int next_core;

/* Every thread of the process, by its handle: when everything stops, where
 * each of them is is all there is to go by (see report_stuck()). */
#define MAX_KNOWN 512
static struct {
	Handle handle;
	const char *what;
} known[MAX_KNOWN];

static void know_thread(Handle handle, const char *what)
{
	for (int i = 0; i < MAX_KNOWN; i++) {
		Handle none = 0;

		if (__atomic_compare_exchange_n(&known[i].handle, &none, handle, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
			known[i].what = what;
			break;
		}
	}
}

/* For nx_host.c, which makes the kernel's timer threads. */
void gx_know_thread(Handle handle, const char *what)
{
	know_thread(handle, what);
}

static int count_threads(void)
{
	int count = 0;

	for (int i = 0; i < MAX_KNOWN; i++)
		count += known[i].handle != 0;
	return count;
}

static void forget_thread(Handle handle)
{
	for (int i = 0; i < MAX_KNOWN; i++)
		if (known[i].handle == handle)
			known[i].handle = 0;
}

static void thread_start(void *p)
{
	struct start *s = p;

	s->fn(s->arg);
}

static int start_thread(void (*fn)(void *), void *arg, size_t stack)
{
	struct start *s = malloc(sizeof(*s));   /* lives as long as the thread */
	int core = core_list[__atomic_fetch_add(&next_core, 1, __ATOMIC_RELAXED) % core_count];
	Result rc;

	if (!s)
		return -1;
	bury_threads();
	s->fn = fn;
	s->arg = arg;
	rc = threadCreate(&s->thread, thread_start, s, NULL, stack, GUEST_PRIO, core);
	/* Horizon has 96 threads for the whole process, and a browser of
	 * a few tabs with Discord's workers went past them: refused, its
	 * pthread_create() failed and it ended. Its pools give back the
	 * threads they no longer use: one of them is waited for, a while. */
	for (int tries = 0; rc == 0x10801 /* the kernel's LimitReached */ && tries < 100; tries++) {
		if (!tries)
			host_log("gx: no thread left (%d of them): waiting for one\n", count_threads());
		svcSleepThread(100000000ULL);
		bury_threads();
		rc = threadCreate(&s->thread, thread_start, s, NULL, stack, GUEST_PRIO, core);
		if (R_SUCCEEDED(rc))
			host_log("gx: a thread was free after %d ms\n", (tries + 1) * 100);
	}
	if (R_SUCCEEDED(rc)) {
		/* It starts on its core but may run on any of the three: a thread
		 * tied to one core waits for the others tied to it, a time slice
		 * at a time, while the other cores sit idle (Chromium ran at 28
		 * frames a second with no thread above 40% of a processor). */
		svcSetThreadCoreMask(s->thread.handle, core, cores);
		know_thread(s->thread.handle, "ours");
		rc = threadStart(&s->thread);
		if (R_FAILED(rc))
			threadClose(&s->thread);
	}
	if (R_FAILED(rc)) {
		host_log("gx: cannot start a thread (%#x), with %d of them\n", rc, count_threads());
		free(s);
		return -1;
	}
	return 0;
}

#ifdef __SWITCH2__
/* Threads that libraries start with pthread_create() and no stack size
 * (the GL driver's shader compilers) get 128 KB from libounce: 1 MB here,
 * for the reason of THREAD_STACK. build-nx.sh links with
 * --wrap=__syscall_thread_create. */
struct __pthread_t;
int __real___syscall_thread_create(struct __pthread_t **thread, void *(*func)(void *), void *arg,
				   void *stack_addr, size_t stack_size);

/* A library's thread (the GL driver's, the video decoder's) runs on any of
 * the cores, as ours do: libnx starts it on the program's first core alone,
 * where all of them then took turns. The GL driver gives the screen its
 * pictures from a thread of its own, which goes before the guest's and the
 * video decoder's, as wl_thread() does. */
struct library_thread {
	void *(*func)(void *);
	void *arg;
	int first;
};

static const char library[] = "library";
static Handle opening_screen;          /* the thread in screen_open() */
static u64 library_ns;                 /* processor time of those that ended */

static void *library_thread_start(void *p)
{
	struct library_thread t = *(struct library_thread *)p;
	Handle me = threadGetCurHandle();
	void *ret;

	free(p);
	svcSetThreadCoreMask(CUR_THREAD_HANDLE, -3, cores);
	if (t.first)
		svcSetThreadPriority(CUR_THREAD_HANDLE, GUEST_PRIO - 1);
	know_thread(me, library);
	ret = t.func(t.arg);
	forget_thread(me);
	__atomic_fetch_add(&library_ns, host_thread_cpu_ns(me), __ATOMIC_RELAXED);
	return ret;
}

/* What the libraries' threads did since the last time: the video decoder's,
 * when it is FFmpeg. */
static void report_libraries(void)
{
	static u64 last;
	u64 sum = __atomic_load_n(&library_ns, __ATOMIC_RELAXED);

	for (int i = 0; i < MAX_KNOWN; i++)
		if (known[i].handle && known[i].what == library)
			sum += host_thread_cpu_ns(known[i].handle);
	if (sum > last + 100000000)
		host_log("gx: the libraries' threads: %lu ms of a processor\n", (unsigned long)((sum - last) / 1000000));
	last = sum;
}

int __wrap___syscall_thread_create(struct __pthread_t **thread, void *(*func)(void *), void *arg,
				   void *stack_addr, size_t stack_size)
{
	struct library_thread *t = malloc(sizeof(*t));
	int ret;

	if (!stack_addr && !stack_size)
		stack_size = 1UL << 20;
	/* Which, by the address of its function (gx.map names it from the
	 * base the fault reports give): the driver's threads are among them. */
	extern char _start[];

	if (profiling)
		host_log("gx: a library starts a thread at %p (gx at %p), %lu KB of stack\n", (void *)func,
		 (void *)_start, (unsigned long)(stack_size >> 10));
	if (!t)
		return __real___syscall_thread_create(thread, func, arg, stack_addr, stack_size);
	t->func = func;
	t->arg = arg;
	t->first = threadGetCurHandle() == opening_screen;
	ret = __real___syscall_thread_create(thread, library_thread_start, t, stack_addr, stack_size);
	if (ret)
		free(t);
	return ret;
}
#endif

#ifdef __SWITCH2__
/*
 * Ends of the process on purpose: abort() (a Rust panic of the GL driver's
 * shader compiler ends there), a failed assert(), diagAbortWithResult(),
 * exit(). On the Switch 2 the system then says only that the program
 * closed: the log is told who called first, with the frames above as far
 * as they can be followed, for gx.map to name (addresses from gx's base).
 * build-nx.sh links with --wrap for each.
 */
static void say_who_ends(const char *what, void *caller)
{
	extern char _start[];
	uintptr_t *fp = __builtin_frame_address(0);

	host_log("\ngx: %s, called from %p (gx at %p), on thread %p\n", what, caller, (void *)_start,
		 (void *)threadGetSelf());
	for (int i = 0; i < 24 && fp && !((uintptr_t)fp & 15); i++) {
		uintptr_t *next = (uintptr_t *)fp[0];

		host_log("gx:   frame %d: return to %p\n", i, (void *)fp[1]);
		if (next <= fp || (uintptr_t)next - (uintptr_t)fp > (16UL << 20))
			break;
		fp = next;
	}
	sync_log();
}

void __real_abort(void) __attribute__((noreturn));
void __wrap_abort(void)
{
	say_who_ends("abort()", __builtin_return_address(0));
	__real_abort();
}

void __real___assert_func(const char *file, int line, const char *func, const char *expr)
	__attribute__((noreturn));
void __wrap___assert_func(const char *file, int line, const char *func, const char *expr)
{
	host_log("\ngx: assertion failed: %s, %s:%d (%s)\n", expr ? expr : "?", file ? file : "?", line,
		 func ? func : "?");
	say_who_ends("assert()", __builtin_return_address(0));
	__real___assert_func(file, line, func, expr);
}

void __real_diagAbortWithResult(Result res) __attribute__((noreturn));
void __wrap_diagAbortWithResult(Result res)
{
	host_log("\ngx: diagAbortWithResult(%#x)\n", res);
	say_who_ends("diagAbortWithResult()", __builtin_return_address(0));
	__real_diagAbortWithResult(res);
}

/* The rest end the program without a word: libounce's locks break it off when
 * the kernel refuses them. The log's own lock may be the one, or be held by a
 * thread that will not run again. */
static void say_last_words(const char *what, void *caller)
{
	static int saying;

	if (__atomic_exchange_n(&saying, 1, __ATOMIC_SEQ_CST))
		return;
	if (!mutexTryLock(&print_lock))
		mutexInit(&print_lock);
	else
		mutexUnlock(&print_lock);
	say_who_ends(what, caller);
}

/*
 * Horizon cannot end a thread from outside, and the Homebrew Menu, which runs
 * in this process after us, wants none left (hand_back()). So each ends itself
 * once `ending` is set, at its next wait for something: these are all the
 * ways there are to wait in what is linked in. At 2 also after any call to a
 * service, for a thread that does nothing else (the network's).
 */
static volatile int ending;
static Handle guard_handle;    /* goes on, as the main thread does: guard() */

/* Every thread but the main one, the libraries' and the kernel's too. A handle
 * may be of one that is gone: its place is for a new one then. */
#define MAX_THREADS 256
static struct {
	Handle handle;
	u32 *volatile key;     /* what it waits for */
} threads[MAX_THREADS + 1];    /* the last: for who is not among them */
static __thread int thread_place;   /* its place there + 1 */

Result __real_svcCreateThread(Handle *out, void *entry, void *arg, void *stack_top, int prio, int cpu);
Result __wrap_svcCreateThread(Handle *out, void *entry, void *arg, void *stack_top, int prio, int cpu)
{
	Result rc = __real_svcCreateThread(out, entry, arg, stack_top, prio, cpu);
	u64 id;

	if (R_FAILED(rc))
		return rc;
	for (int gone = 0; gone < 2; gone++)
		for (int i = 0; i < MAX_THREADS; i++) {
			Handle was = threads[i].handle;

			if ((!was || (gone && R_FAILED(svcGetThreadId(&id, was)))) &&
			    __atomic_compare_exchange_n(&threads[i].handle, &was, *out, false, __ATOMIC_SEQ_CST,
							__ATOMIC_SEQ_CST))
				return rc;
		}
	return rc;   /* hand_back() finds it by the number of threads */
}

static void end_if_over(u32 *lock)
{
	Handle me;

	if (!ending)
		return;
	me = threadGetCurHandle();
	if (me == envGetMainThreadHandle() || me == guard_handle)
		return;
	/* The wait gave it the lock, which another thread may want. */
	if (lock && (*lock & ~0x40000000U) == me)
		mutexUnlock(lock);
	svcExitThread();
}

static void waits_for(u32 *key)
{
	if (!thread_place) {
		Handle me = threadGetCurHandle();

		while (thread_place < MAX_THREADS && threads[thread_place].handle != me)
			thread_place++;
		thread_place++;
	}
	threads[thread_place - 1].key = key;
}

Result __real_svcWaitProcessWideKeyAtomic(u32 *lock, u32 *key, u32 self_tag, u64 timeout);
Result __wrap_svcWaitProcessWideKeyAtomic(u32 *lock, u32 *key, u32 self_tag, u64 timeout)
{
	Result rc;

	waits_for(key);
	end_if_over(lock);
	rc = __real_svcWaitProcessWideKeyAtomic(lock, key, self_tag, timeout);
	waits_for(NULL);
	end_if_over(lock);
	return rc;
}

Result __real_svcWaitSynchronization(s32 *index, const Handle *handles, s32 count, u64 timeout);
Result __wrap_svcWaitSynchronization(s32 *index, const Handle *handles, s32 count, u64 timeout)
{
	Result rc = __real_svcWaitSynchronization(index, handles, count, timeout);

	end_if_over(NULL);
	return rc;
}

void __real_svcSleepThread(s64 ns);
void __wrap_svcSleepThread(s64 ns)
{
	/* In pieces: nothing wakes a thread from its sleep. */
	for (; ns > 100000000; ns -= 100000000) {
		__real_svcSleepThread(100000000);
		end_if_over(NULL);
	}
	__real_svcSleepThread(ns);
	end_if_over(NULL);
}

Result __real_svcSendSyncRequest(Handle session);
Result __wrap_svcSendSyncRequest(Handle session)
{
	Result rc = __real_svcSendSyncRequest(session);

	/* Not in the middle of the log's file, which hand_back() still needs. */
	if (ending > 1 && !mutexIsLockedByCurrentThread(&log_file_lock))
		end_if_over(NULL);
	return rc;
}

static NX_NORETURN void stop_here(void);
void __real_svcExitProcess(void) __attribute__((noreturn));
void __real_svcBreak(u32 reason, uintptr_t address, uintptr_t size);
void __wrap_svcBreak(u32 reason, uintptr_t address, uintptr_t size)
{
	char what[64];

	snprintf(what, sizeof(what), "svcBreak(%#x, %#lx, %lu)", reason, (unsigned long)address, (unsigned long)size);
	say_last_words(what, __builtin_return_address(0));
	if (ending)
		__real_svcExitProcess();   /* on the way out anyway: not as a crash */
	if (reason & BreakReason_NotificationOnlyFlag)
		__real_svcBreak(reason, address, size);
	else
		stop_here();   /* not as a crash either: the system would report it */
}

void __wrap_svcExitProcess(void)
{
	say_last_words("svcExitProcess()", __builtin_return_address(0));
	__real_svcExitProcess();
}

Result __real_svcArbitrateLock(u32 owner, u32 *lock, u32 self_tag);
Result __wrap_svcArbitrateLock(u32 owner, u32 *lock, u32 self_tag)
{
	Result rc = __real_svcArbitrateLock(owner, lock, self_tag);

	end_if_over(lock);
	if (R_FAILED(rc)) {
		char what[128];

		snprintf(what, sizeof(what), "the kernel refuses a lock (%#x): %p, held by %#x, wanted by %#x, now %#x;", rc,
			 (void *)lock, owner, self_tag, *(volatile u32 *)lock);
		say_last_words(what, __builtin_return_address(0));
	}
	return rc;
}

Result __real_svcArbitrateUnlock(u32 *lock);
Result __wrap_svcArbitrateUnlock(u32 *lock)
{
	Result rc = __real_svcArbitrateUnlock(lock);

	if (R_FAILED(rc)) {
		char what[96];

		snprintf(what, sizeof(what), "the kernel refuses to pass on a lock (%#x): %p, now %#x;", rc, (void *)lock,
			 *(volatile u32 *)lock);
		say_last_words(what, __builtin_return_address(0));
	}
	return rc;
}

void __real_exit(int code) __attribute__((noreturn));
void __wrap_exit(int code)
{
	host_log("\ngx: exit(%d)\n", code);
	say_who_ends("exit()", __builtin_return_address(0));
	__real_exit(code);
}
#endif

int host_thread_start(void (*fn)(void *), void *arg)
{
	return start_thread(fn, arg, THREAD_STACK);
}

void host_thread_exit(void)
{
	struct start *s = (struct start *)threadGetSelf();

	mutexLock(&ended_lock);
	s->next = ended;
	ended = s;
	mutexUnlock(&ended_lock);
	threadExit();
	__builtin_unreachable();
}

void host_yield(void) { svcSleepThread(YieldType_WithCoreMigration); }

/*
 * Every syscall of the kernel, the guest's and ours, runs at the kernel's
 * priority (the NRO is linked with --wrap=lkl_syscall). The kernel has one
 * processor, which threads hand to each other through semaphores; a guest
 * thread woken to take it had to wait for its core, busy with guest threads
 * of the same priority as itself, and a syscall took half a millisecond when
 * a browser was busy. And one of our threads below the kernel's priority
 * that held that processor was kept off its core by those that wanted it.
 */
#define KERNEL_PRIO 0x2C

long __real_lkl_syscall(long no, long *params);
static int no_kernel_prio;   /* -xb */

long __wrap_lkl_syscall(long no, long *params)
{
	s32 prio = KERNEL_PRIO;
	long ret;

	if (no_kernel_prio)
		return __real_lkl_syscall(no, params);
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio <= KERNEL_PRIO)
		return __real_lkl_syscall(no, params);
	svcSetThreadPriority(CUR_THREAD_HANDLE, KERNEL_PRIO);
	ret = __real_lkl_syscall(no, params);
	svcSetThreadPriority(CUR_THREAD_HANDLE, prio);
	return ret;
}

/* What the guest asks of a thread's priority (gsys.c): 0 as the others, 1
 * before them (Chromium's display, input and I/O threads ask for that, with a
 * nice value below 0), 2 before those too (real time: audio). Horizon only
 * time-slices GUEST_PRIO, so a thread above it runs until it waits: only
 * threads that wait often are put there. Syscalls still run at KERNEL_PRIO
 * (__wrap_lkl_syscall() restores what was there). */
int host_thread_priority(uint64_t thread, int level)
{
	static const int prio[] = { GUEST_PRIO, GUEST_PRIO - 1, GUEST_PRIO - 2 };

	if (level < 0 || level > 2)
		return -1;
	return R_FAILED(svcSetThreadPriority((Handle)thread, prio[level])) ? -1 : 0;
}

void host_in_kernel(int in)
{
	svcSetThreadPriority(CUR_THREAD_HANDLE, in ? KERNEL_PRIO : GUEST_PRIO);
}

uint64_t host_thread_self(void) { return threadGetCurHandle(); }

uint64_t host_thread_cpu_ns(uint64_t thread)
{
	u64 ticks = 0;

	/* On every core (-1). */
	if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, (Handle)thread, (u64)-1)))
		return 0;
	return armTicksToNs(ticks);
}

static void export_file(void);

void host_exit(int code)
{
	export_file();
	gmem_report();
	host_log("\ngx: the program exited with code %d. Press + to quit.\n", code);
	sync_log();
	finished = 1;
	/* With a window its last picture stays on the screen, as if it hung:
	 * out, or the error dialog first. */
	if (wayland) {
		if (code)
			crashed = 1;
		else
			__atomic_store_n(&quit_wanted, 1, __ATOMIC_SEQ_CST);
	}
	/* Other guest threads are left alone: Horizon cannot stop them, and
	 * quitting ends the whole process. */
	for (;;)
		svcSleepThread(1000000000ULL);
}

struct host_lock { Mutex m; };
struct host_cond { CondVar c; };

struct host_lock *host_lock_new(void)
{
	struct host_lock *l = malloc(sizeof(*l));

	mutexInit(&l->m);
	return l;
}

void host_lock_acquire(struct host_lock *l) { mutexLock(&l->m); }
void host_lock_release(struct host_lock *l) { mutexUnlock(&l->m); }

struct host_cond *host_cond_new(void)
{
	struct host_cond *c = malloc(sizeof(*c));

	condvarInit(&c->c);
	return c;
}

int host_cond_wait(struct host_cond *c, struct host_lock *l, int64_t ns)
{
	if (ns < 0) {
		condvarWait(&c->c, &l->m);
		return 0;
	}
	return R_FAILED(condvarWaitTimeout(&c->c, &l->m, ns));
}

void host_cond_signal(struct host_cond *c) { condvarWakeOne(&c->c); }

/* ---------- the rest of the host interface ---------- */

void host_random(void *buf, size_t len) { randomGet(buf, len); }

uint64_t host_now_ns(void) { return armTicksToNs(armGetSystemTick()); }

uint64_t host_hwcap(int which)
{
#ifdef __SWITCH2__
	return which ? 0 : GX_HWCAP_A78C;
#else
	return which ? 0 : GX_HWCAP_A57;
#endif
}

/* ---------- host functions for the guest: EGL and GLES ---------- */

/* Every EGL and GLES function of the libraries linked in (Mesa), made by
 * build-nx.sh: there is no dlsym() here. */
extern const struct gx_gl_entry {
	const char *name;
	void (*fn)(void);
} gx_gl_table[];

/* Whatever the guest asks for, the console's own display. Said once in the
 * log, with what came of it, and whenever it fails. */
static EGLDisplay gl_display_for(const char *how, unsigned platform)
{
	static int said;
	EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);

	if (dpy == EGL_NO_DISPLAY || !said++)
		host_log("gx: gl: %s (platform %#x): display %p (%#x)\n", how, platform, dpy,
			 dpy == EGL_NO_DISPLAY ? eglGetError() : EGL_SUCCESS);
	/* ANGLE takes the display only if eglGetError() then says
	 * EGL_SUCCESS: no error left by an earlier call (the driver's own
	 * device query). Reading it clears it. */
	if (dpy != EGL_NO_DISPLAY)
		eglGetError();
	return dpy;
}

static EGLDisplay gl_get_display(void *native)
{
	return gl_display_for("eglGetDisplay", 0);
}

/*
 * EGL devices. ANGLE (Chromium's GL) on Wayland reaches a display only
 * through a device: eglQueryDevicesEXT(), then eglGetPlatformDisplayEXT()
 * with EGL_PLATFORM_DEVICE_EXT, which gl_get_platform_display() answers with
 * the console's display. Mesa for the Switch lists a device; OunceVK, the
 * Switch 2's, lists none, and ANGLE then gives up ("Failed to get system egl
 * display") without asking for a display at all. A driver without one gets
 * this one, which is nothing else: no DRM file (ANGLE then skips its choice
 * of a DRM device), no attributes.
 */
#define GX_EGL_DEVICE ((void *)0x67786576)   /* "gxev" */

static EGLBoolean gl_query_devices(EGLint max, void **devices, EGLint *count)
{
	EGLBoolean (*real)(EGLint, void **, EGLint *) =
		(EGLBoolean (*)(EGLint, void **, EGLint *))eglGetProcAddress("eglQueryDevicesEXT");
	EGLint n = 0;
	EGLBoolean ret = real ? real(max, devices, &n) : EGL_FALSE;
	static int said;

	if (!said++)
		host_log("gx: gl: the driver lists %d EGL devices%s\n", ret ? n : -1,
			 ret && n ? "" : ": the guest gets gx's");
	if (ret && n) {
		*count = n;
		return ret;
	}
	if (devices && max > 0)
		devices[0] = GX_EGL_DEVICE;
	*count = 1;
	return EGL_TRUE;
}

static const char *gl_query_device_string(void *device, EGLint name)
{
	const char *(*real)(void *, EGLint) =
		(const char *(*)(void *, EGLint))eglGetProcAddress("eglQueryDeviceStringEXT");

	if (device == GX_EGL_DEVICE || !real)
		return NULL;
	return real(device, name);
}

static EGLBoolean gl_query_device_attrib(void *device, EGLint attribute, EGLAttrib *value)
{
	EGLBoolean (*real)(void *, EGLint, EGLAttrib *) =
		(EGLBoolean (*)(void *, EGLint, EGLAttrib *))eglGetProcAddress("eglQueryDeviceAttribEXT");

	if (device == GX_EGL_DEVICE || !real)
		return EGL_FALSE;
	return real(device, attribute, value);
}

static EGLDisplay gl_get_platform_display(EGLenum platform, void *native, const EGLAttrib *attribs)
{
	return gl_display_for("eglGetPlatformDisplay", platform);
}

static EGLSurface window_surface = EGL_NO_SURFACE;

static volatile unsigned gl_swaps;

/* A function of the EGL and GLES linked in, the real one, by its name. */
static void *gl_raw(const char *name)
{
	for (const struct gx_gl_entry *e = gx_gl_table; e->name; e++)
		if (!strcmp(name, e->name))
			return (void *)e->fn;
	return (void *)eglGetProcAddress(name);
}

/* The screen, for glwin.c, which the console gives up. */
static void *gl_screen(void *dpy, void *config)
{
	NWindow *win = nwindowGetDefault();
	int portrait = wl_height > wl_width;

	console_off();
	/* In pixels: on a TV, 1.5 of them to the window's every unit (wl.h). */
	u32 w = (u32)(wl_width * wl_scale + 0.5f), h = (u32)(wl_height * wl_scale + 0.5f);

	/* Portrait: the window's pictures are as tall as the screen is wide.
	 * The screen is a square as long as that, so that they fit, and the
	 * console shows its top, as wide as the screen, where glwin.c lays the
	 * picture turned a quarter to the left (its top on the left of the
	 * screen). The console's own turning is not used: a TV shows nothing
	 * of a picture taller than itself. See poll_input() for the touch
	 * screen and the pad. */
	nwindowReleaseBuffers(win);
	nwindowSetTransform(win, 0);
#ifdef __SWITCH2__
	/* The Switch 2 neither crops nor turns (it stretched any buffer to the
	 * screen): the screen stays as the console is held flat, and glwin.c
	 * draws the tall window in it turned (its canvas). */
	if (portrait) {
		nwindowSetDimensions(win, h, w);
		nwindowSetCrop(win, 0, 0, h, w);
	} else {
		nwindowSetDimensions(win, w, h);
		nwindowSetCrop(win, 0, 0, w, h);
	}
#else
	if (portrait) {
		nwindowSetDimensions(win, h, h);
		nwindowSetCrop(win, 0, 0, h, w);
	} else {
		nwindowSetDimensions(win, w, h);
		nwindowSetCrop(win, 0, 0, w, h);
	}
#endif
	window_surface = eglCreateWindowSurface(dpy, config, win, NULL);
	/* Refused while the window's buffers are not all back from the old
	 * screen (Zink, VK_ERROR_NATIVE_WINDOW_IN_USE_KHR): then the picture
	 * froze and the program died. A moment, and again. */
	for (int tries = 0; window_surface == EGL_NO_SURFACE && tries < 20; tries++) {
		host_log("gx: gl: the screen is refused (%#x), again in 50 ms\n", eglGetError());
		svcSleepThread(50000000ULL);
		nwindowReleaseBuffers(win);
		window_surface = eglCreateWindowSurface(dpy, config, win, NULL);
	}
	if (window_surface == EGL_NO_SURFACE)
		host_log("gx: gl: no window surface (%#x)\n", eglGetError());
	else
		host_log("gx: gl: the guest has the screen\n");
	return window_surface == EGL_NO_SURFACE ? NULL : window_surface;
}

/* How smooth the pictures came: gaps between two of them over 50 and 100 ms,
 * and the longest, since the watchdog last said. */
static volatile unsigned gl_gaps50, gl_gaps100;
static volatile uint64_t gl_gap_max, gl_last_ns;

static void gl_presented(void *dpy, void *screen)
{
	uint64_t now = host_now_ns(), gap = gl_last_ns ? now - gl_last_ns : 0;

	gl_last_ns = now;
	gl_swaps++;
	if (gap > 50000000ULL)
		gl_gaps50++;
	if (gap > 100000000ULL) {
		gl_gaps100++;
		/* When, to be set against what else happened then. */
		if (profiling)
			host_log("gx: gl: no picture for %lu ms\n", (unsigned long)(gap / 1000000));
	}
	if (gap > gl_gap_max)
		gl_gap_max = gap;
}

static const uint32_t *gl_cursor(int *x, int *y, int *width, int *height);
/* The screen, between the guest's thread that draws and the one that shows
 * the pointer moving (pointer_painter()). */
static Mutex gl_screen_lock;

static void gl_lock(int on)
{
	if (on)
		mutexLock(&gl_screen_lock);
	else
		mutexUnlock(&gl_screen_lock);
}

static const struct glwin_host gl_host = { gl_raw, gl_screen, gl_presented, overlay_picture, gl_cursor, gl_lock };

/* The guest's windows are glwin.c's: it puts them together on the screen. */
static EGLSurface gl_create_window_surface(EGLDisplay dpy, EGLConfig config, void *window,
					   const void *attribs)
{
	void *surface = glwin_create(dpy, config, window);

	if (!surface)
		host_log("gx: gl: no surface for a window (%#x)\n", eglGetError());
	return surface ? surface : EGL_NO_SURFACE;
}

static EGLSurface gl_get_current_surface(EGLint which)
{
	return glwin_current_surface(which);
}

static EGLBoolean gl_surface_attrib(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint value)
{
	return eglSurfaceAttrib(dpy, glwin_surface(surface), attribute, value);
}

static EGLBoolean gl_destroy_surface(EGLDisplay dpy, EGLSurface surface)
{
	int done = glwin_destroy(dpy, surface);

	return done < 0 ? eglDestroySurface(dpy, surface) : done;
}

/* Mesa on the Switch says a window surface is 0 by 0 (seen on hardware, at
 * least before the first frame); the window knows better. */
static EGLBoolean gl_query_surface(EGLDisplay dpy, EGLSurface surface, EGLint attribute,
				   EGLint *value)
{
	EGLBoolean ret;
	u32 width = 0, height = 0;

	int done = glwin_query(dpy, surface, attribute, value);

	if (done >= 0)
		return done;
	ret = eglQuerySurface(dpy, surface, attribute, value);
	if (ret && value && *value <= 0 && surface == window_surface &&
	    (attribute == EGL_WIDTH || attribute == EGL_HEIGHT) &&
	    R_SUCCEEDED(nwindowGetDimensions(nwindowGetDefault(), &width, &height)))
		*value = attribute == EGL_WIDTH ? width : height;
	return ret;
}

static EGLBoolean gl_terminate(EGLDisplay dpy)
{
	EGLBoolean ret = eglTerminate(dpy);

#ifndef __SWITCH2__
	/* Not on the Switch 2: the console's frame registration would stand in
	 * the way of the GPU's next one (gl_initialize()). The log has it all. */
	console_back();
#endif
	return ret;
}

/* What follows only watches: a guest that draws with the GPU (a Chromium told
 * to) says little about why it gave up, and the log is all there is to go by. */
static EGLBoolean gl_swap_buffers(EGLDisplay dpy, EGLSurface surface)
{
	int done = glwin_swap(dpy, surface);

	return done < 0 ? eglSwapBuffers(dpy, surface) : done;
}

/* With the parts that changed: the whole of it is shown all the same. */
static EGLBoolean gl_swap_buffers_with_damage(EGLDisplay dpy, EGLSurface surface,
					      const EGLint *rects, EGLint count)
{
	return gl_swap_buffers(dpy, surface);
}

static EGLBoolean gl_initialize(EGLDisplay dpy, EGLint *major, EGLint *minor)
{
	EGLBoolean ret;

#ifdef __SWITCH2__
	/* The console first: on the Switch 2 its framebuffer (libounce's CPU
	 * window) holds the GPU service's frame registration, which a process
	 * makes once, and the driver's own registration (OunceVK's GPU
	 * bootstrap) was refused (stage 4, error 10, 0x200f3). */
	console_off();
	/* Setting gx_hostcall_tracing here puts each call the guest makes from
	 * here on in the log (gx_hostcall_trace()): the way to find a fault on
	 * the Switch 2, which ends the process without a word. Slow: off. */
#endif
	ret = eglInitialize(dpy, major, minor);

	if (!ret)
		host_log("gx: gl: eglInitialize failed (%#x)\n", eglGetError());
	else
		host_log("gx: gl: EGL %s, %s\n", eglQueryString(dpy, EGL_VERSION),
			 eglQueryString(dpy, EGL_EXTENSIONS));
	return ret;
}

static EGLBoolean gl_choose_config(EGLDisplay dpy, const EGLint *attribs, EGLConfig *configs,
				   EGLint size, EGLint *count)
{
	EGLBoolean ret = eglChooseConfig(dpy, attribs, configs, size, count);

	if (!ret || (count && !*count)) {
		host_log("gx: gl: eglChooseConfig found nothing (%#x) for", ret ? 0 : eglGetError());
		for (int i = 0; attribs && attribs[i] != EGL_NONE && i < 40; i += 2)
			host_log(" %#x=%#x", attribs[i], attribs[i + 1]);
		host_log("\n");
	}
	return ret;
}

static EGLContext gl_create_context(EGLDisplay dpy, EGLConfig config, EGLContext share,
				    const EGLint *attribs)
{
	EGLContext ret = eglCreateContext(dpy, config, share, attribs);

	/* EGL 1.5's robustness attributes (what ANGLE asks with), which a driver
	 * of EGL 1.4 refuses (OunceVK): the same in EGL_EXT_create_context_robustness's
	 * words. Without them ANGLE settled for less than OpenGL ES 3, and
	 * Chromium, which wants that, went without its GPU features. */
	if (ret == EGL_NO_CONTEXT && attribs) {
		EGLint fixed[64];
		int n = 0, changed = 0;

		for (int i = 0; attribs[i] != EGL_NONE && n + 3 < 64; i += 2) {
			EGLint name = attribs[i];

			if (name == 0x31BD) {          /* EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY */
				name = 0x3138;         /* ..._EXT */
				changed = 1;
			} else if (name == 0x31B2) {   /* EGL_CONTEXT_OPENGL_ROBUST_ACCESS */
				name = 0x30BF;         /* EGL_CONTEXT_OPENGL_ROBUST_ACCESS_EXT */
				changed = 1;
			}
			fixed[n++] = name;
			fixed[n++] = attribs[i + 1];
		}
		fixed[n] = EGL_NONE;
		if (changed) {
			ret = eglCreateContext(dpy, config, share, fixed);
			host_log("gx: gl: eglCreateContext again with EGL_EXT_create_context_robustness: %s\n",
				 ret == EGL_NO_CONTEXT ? "refused too" : "made");
		}
	}
	if (ret != EGL_NO_CONTEXT)
		host_log("gx: gl: context %p made (shares %p)\n", ret, share);
	if (ret == EGL_NO_CONTEXT) {
		host_log("gx: gl: eglCreateContext failed (%#x) for", eglGetError());
		for (int i = 0; attribs && attribs[i] != EGL_NONE && i < 40; i += 2)
			host_log(" %#x=%#x", attribs[i], attribs[i + 1]);
		host_log("\n");
	}
	return ret;
}

static EGLBoolean gl_destroy_context(EGLDisplay dpy, EGLContext context)
{
	host_log("gx: gl: context %p destroyed\n", context);
	return eglDestroyContext(dpy, context);
}

static EGLSurface gl_create_pbuffer_surface(EGLDisplay dpy, EGLConfig config, const EGLint *attribs)
{
	EGLSurface ret = eglCreatePbufferSurface(dpy, config, attribs);

	if (ret == EGL_NO_SURFACE)
		host_log("gx: gl: eglCreatePbufferSurface failed (%#x)\n", eglGetError());
	return ret;
}

static EGLBoolean gl_make_current(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext context)
{
	static int said, failures;
	EGLBoolean ret = glwin_make_current(dpy, draw, read, context) > 0;

	if (!ret && failures++ < 8) {
		host_log("gx: gl: eglMakeCurrent failed (%#x), surface %p, context %p\n",
			 eglGetError(), draw, context);
	} else if (ret && context != EGL_NO_CONTEXT && !said) {
		said = 1;
		host_log("gx: gl: %s, %s\n", (const char *)glGetString(GL_RENDERER),
			 (const char *)glGetString(GL_VERSION));
	}
	return ret;
}

/* The driver would call the guest's function from the host's side of things,
 * which cannot be done (see gx_hostcall): it gets no messages. */
static void gl_debug_message_callback(void *callback, const void *param)
{
}

/*
 * The sample counts of a format, which ANGLE asks of every format it knows
 * when it starts. OunceVK (Zink over NVK, the Switch 2's) ended the process
 * in there (traced: the last call of the log, in a run of them), so they are
 * not asked of it: none, which GLES allows (no multisampling), and Chromium
 * does without. Anything else asked goes to the driver, said in the log
 * first while the calls are traced.
 */
#ifdef __SWITCH2__
#define GX_GL_SAMPLES 0x80A9
#define GX_GL_NUM_SAMPLE_COUNTS 0x9380

static void gl_get_internalformativ(GLenum target, GLenum internalformat, GLenum pname,
				    GLsizei count, GLint *params)
{
	extern volatile int gx_hostcall_tracing;
	void (*real)(GLenum, GLenum, GLenum, GLsizei, GLint *) =
		(void (*)(GLenum, GLenum, GLenum, GLsizei, GLint *))eglGetProcAddress("glGetInternalformativ");

	/* One count, 4: what OpenGL ES 3 asks at least (GL_MAX_SAMPLES), and
	 * the GPU has. With none, ANGLE offered only OpenGL ES 2, which
	 * Chromium refused ("eglCreateContext ES 3.0 failed"). */
	if (pname == GX_GL_NUM_SAMPLE_COUNTS) {
		if (count > 0 && params)
			params[0] = 1;
		return;
	}
	if (pname == GX_GL_SAMPLES) {
		if (count > 0 && params)
			params[0] = 4;
		return;
	}
	if (gx_hostcall_tracing)
		host_log("gx: gl: glGetInternalformativ(%#x, %#x, %#x, %d)\n", target, internalformat,
			 pname, count);
	if (real)
		real(target, internalformat, pname, count, params);
}
#endif

/* Textures of 32 MB or more: the GPU's memory comes out of the host's heap
 * in one piece, which a heap in pieces may not have although it has as much
 * in all; when the driver refuses one, the browser's GPU context is lost and
 * it dies. Said, to know what asked. */
void glTexStorage2D(GLenum, GLsizei, GLenum, GLsizei, GLsizei);

static void big_texture(const char *what, int w, int h)
{
	static int said;

	if ((uint64_t)w * h * 4 >= (32UL << 20) && said < 20 && ++said)
		host_log("gx: gl: %s of %dx%d (%lu MB)\n", what, w, h,
			 (unsigned long)((uint64_t)w * h * 4 >> 20));
}

static void gl_tex_storage_2d(GLenum target, GLsizei levels, GLenum format, GLsizei w, GLsizei h)
{
	big_texture("texture", w, h);
	glTexStorage2D(target, levels, format, w, h);
}

static void gl_tex_image_2d(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
			    GLint border, GLenum format, GLenum type, const void *pixels)
{
	if (!level)
		big_texture("image", w, h);
	glTexImage2D(target, level, internal, w, h, border, format, type, pixels);
}

/* ---------- the processor's speed ---------- */

/*
 * The console's processor goes faster in its boost mode (the system's "fast
 * load"), which throttles the GPU meanwhile: while the browser starts
 * (STARTUP_BOOST_NS at most), while a page loads (PAGE_BOOST_NS at most a
 * page), while a button is held and for a while after it, and while it has a
 * video of 4K to decode, which is mostly work for the processor, and not
 * otherwise.
 */
#define STARTUP_BOOST_NS 40000000000ULL
#define PAGE_BOOST_NS 20000000000ULL
#define BUTTON_BOOST_NS 10000000000ULL
#define VIDEO_BOOST_NS 2000000000ULL

static volatile u64 startup_until, page_until, button_until;   /* host_now_ns() */

/* A page loaded ends the start's boost too: the browser has started. */
void host_busy(int on)
{
	page_until = on ? host_now_ns() + PAGE_BOOST_NS : 0;
	if (!on)
		startup_until = 0;
}

/* The boost as it should be now: from host_tick(), without a thread of its
 * own (the process's threads run out, see log_tick()). */
static void boost_tick(void)
{
	static int boosted, broken;
	u64 now = host_now_ns();
	int want = now < startup_until || now < page_until || now < button_until ||
		   now < video_large_at() + VIDEO_BOOST_NS;

	if (broken || want == boosted)
		return;
	Result rc = appletSetCpuBoostMode(want ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal);

	if (R_FAILED(rc)) {
		host_log("gx: no boost for the processor (%#x)\n", rc);
		broken = 1;
		return;
	}
	boosted = want;
	host_log("gx: processor %s (it took %lu us)\n", want ? "boosted" : "at its usual speed",
		 (unsigned long)((host_now_ns() - now) / 1000));
}

/* How fast the processor goes, which the system does not say: additions that
 * each need the one before take a cycle each. The best of a few, for a thread
 * may be made to wait. */
static unsigned processor_mhz(void)
{
	u64 best = ~0ULL;

	for (int i = 0; i < 8; i++) {
		u64 start = armGetSystemTick(), rounds = 2000, sum = 0;

		asm volatile("1:\n.rept 32\nadd %0, %0, #1\n.endr\nsubs %1, %1, #1\nb.ne 1b"
			     : "+r"(sum), "+r"(rounds) : : "cc");
		start = armGetSystemTick() - start;
		if (start < best)
			best = start;
	}
	return 2000 * 32 * 1000 / armTicksToNs(best);
}

/* The speed, and how busy each core was since the last time, with the
 * system's own work. A core tells its idle time only to a thread on it, and
 * the guest's threads would not make room there for one of their priority. */
static void say_load(void)
{
	extern char *fake_heap_start, *fake_heap_end;
	static u64 idle_before[64], asked[64];
	char busy[200] = "";
	s32 preferred;
	u64 allowed;

	svcGetThreadCoreMask(&preferred, &allowed, CUR_THREAD_HANDLE);
	svcSetThreadPriority(CUR_THREAD_HANDLE, GUEST_PRIO - 1);
	for (int i = 0; i < core_count; i++) {
		int core = core_list[i];
		u64 idle, now;

		svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1U << core);
		if (R_FAILED(svcGetInfo(&idle, InfoType_IdleTickCount, INVALID_HANDLE, TickCountInfo_Total)))
			continue;
		now = armGetSystemTick();
		if (asked[core])
			snprintf(busy + strlen(busy), sizeof(busy) - strlen(busy), " %d%%", 100 - (int)((idle - idle_before[core]) * 100 / (now - asked[core])));
		idle_before[core] = idle;
		asked[core] = now;
	}
	svcSetThreadCoreMask(CUR_THREAD_HANDLE, preferred, allowed);
	svcSetThreadPriority(CUR_THREAD_HANDLE, GUEST_PRIO);
	host_log("gx: processor: %u MHz, cores busy:%s; free: %lu MB for the app, %lu MB for the rest\n", processor_mhz(), busy,
		 (unsigned long)(pool_free * GX_PAGE >> 20), (unsigned long)((fake_heap_end - fake_heap_start - mallinfo().uordblks) >> 20));
}

/*
 * While sound is heard or a video moves, the system is told media is playing:
 * it then neither dims the screen nor goes to sleep for want of buttons
 * pressed, as it did in the middle of a video. A quiet scene has no sound to
 * speak of, a page with music no video. Ten seconds of neither and it may.
 */
#define MEDIA_QUIET_NS 10000000000ULL
static u64 last_heard;

static void media_tick(void)
{
	static int said = 1;   /* booster_start() */
	u64 heard = __atomic_load_n(&last_heard, __ATOMIC_RELAXED), seen = picture_time();
	u64 last = heard > seen ? heard : seen;
	int playing = last && host_now_ns() < last + MEDIA_QUIET_NS;

	if (playing != said) {
		said = playing;
		appletSetMediaPlaybackState(playing);
		host_log("gx: %s\n", playing ? "media playing, no sleep" : "no media playing, sleep allowed");
	}
}

/* No sleep either until the program has a window and host_tick() decides: the
 * first start downloads and compiles for minutes without a button pressed. */
static void booster_start(void)
{
	startup_until = host_now_ns() + STARTUP_BOOST_NS;
	boost_tick();
	appletSetMediaPlaybackState(true);
}

/* What runs now and then without a thread of its own: from host_input(),
 * which the browser's loop calls every few milliseconds. */
static void host_tick(void)
{
	static u64 last_log, last_boost;
	u64 now = host_now_ns();

	if (now - last_log > 20000000ULL) {
		last_log = now;
		log_tick();
	}
	if (now - last_boost > 200000000ULL) {
		last_boost = now;
		boost_tick();
		media_tick();
	}
}

/* ---------- host functions for the guest: sound ---------- */

/*
 * What the guest's libasound (guest/asound.c) plays goes to the console's
 * audio output: 48000 frames a second of two samples of 16 bits, which is
 * also what a browser asks for, or of six (a film's 5.1). The guest's thread
 * leaves the frames in a ring; a thread of ours hands them to the system a
 * chunk at a time, keeping a couple of chunks ahead of what is being played.
 */
#define AUDIO_RING 16384                /* frames: a third of a second, each stream */
#define AUDIO_CHUNK 1024                /* frames: a page of memory, as the system wants */
#define AUDIO_CHUNKS 4
#define AUDIO_AHEAD 3
/*
 * Streams played at once, mixed here: a browser opens one for a page's
 * WebAudio and others for its <audio> and <video>, each its own. With one
 * only, the second was refused, and Chromium played nothing of it (a voice
 * message on Discord, whose page holds an AudioContext).
 */
#define AUDIO_STREAMS 8

static Mutex audio_lock;
static CondVar audio_more;              /* there is something to play */
static struct audio_stream {
	int used;
	int paused;                     /* what it has waits */
	int channels;                   /* 2 or 6 */
	u64 written, taken;             /* frames into the ring, and out of it */
	s16 ring[AUDIO_RING * SOUND_CHANNELS];
} audio_streams[AUDIO_STREAMS];
static volatile int audio_pending;      /* chunks the system has and has not played */
static int audio_started;

/* How much was played and how loud, for videos said to have no sound. */
static void say_loudness(u64 frames, int peak)
{
	static u64 played;
	static int loudest;

	played += frames;
	if (peak > loudest)
		loudest = peak;
	if (played < 10 * 48000)
		return;
	host_log("gx: sound: 10 s played, at most %d%% of full loudness\n", loudest * 100 / 32768);
	played = loudest = 0;
}

/* The console's IAudioDevice. Not by auddevInitialize(), which opens audren:u
 * itself: a program made for the Switch 2 may not. */
static Result open_audio_device(Service *device)
{
	u64 user = appletGetAppletResourceUserId();
	Service manager;
	Result rc;

#ifdef __SWITCH2__
	rc = auduOpenAudioRendererManager(&manager);
#else
	rc = smGetService(&manager, "audren:u");
#endif
	if (R_FAILED(rc))
		return rc;
	/* GetAudioDeviceService */
	rc = serviceDispatchIn(&manager, 2, user, .out_num_objects = 1, .out_objects = device);
	serviceClose(&manager);
	return rc;
}

static Service audio_device;

/*
 * How many channels the console plays: six if its sound goes to a surround
 * system, else two. Asked for again as it plays, as docking changes it.
 */
static int console_channels(void)
{
	static int channels;
	static u64 asked;
	AudioDeviceName name = { 0 };
	s32 active = 0;
	int now;
	Result rc = 0;

	if (channels && host_now_ns() - asked < 1000000000ULL)
		return channels;
	asked = host_now_ns();
	if (!serviceIsActive(&audio_device))
		rc = open_audio_device(&audio_device);
	if (R_SUCCEEDED(rc))            /* GetActiveChannelCount */
		rc = serviceDispatchOut(&audio_device, 5, active);
	now = R_SUCCEEDED(rc) && active >= SOUND_CHANNELS ? SOUND_CHANNELS : 2;
	if (now != channels && R_FAILED(rc)) {
		host_log("gx: sound: the console does not say how many channels it plays (%#x): stereo\n", rc);
	} else if (now != channels) {
		/* GetActiveAudioDeviceNameAuto */
		serviceDispatch(&audio_device, 10, .buffer_attrs = { SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out },
				.buffers = { { &name, sizeof(name) } });
		host_log("gx: sound: the console plays %d channels, on %.64s\n", active, name.name);
	}
	return channels = now;
}

/*
 * The output with so many channels in place of the one there is: libounce
 * opens the first with two, and has room for one only. Returns how many it
 * has: two if it cannot have more, 0 if there is no output at all.
 */
static int audio_output(int channels)
{
	char any[0x100] = "", name[0x100];
	u32 rate = 0, opened = 0;
	PcmFormat format = 0;
	AudioOutState state = 0;
	Result rc;

	audoutStopAudioOut();
	audoutExit();
	audio_pending = 0;
	rc = audoutInitialize();
	if (R_SUCCEEDED(rc) && channels != 2) {
		serviceClose(audoutGetServiceSession_AudioOut());
		rc = audoutOpenAudioOut(any, name, 48000, channels, &rate, &opened, &format, &state);
		if (R_FAILED(rc) || opened != (u32)channels) {
			host_log("gx: sound: no output of %d channels (%#x, %u): stereo\n", channels, rc, opened);
			audoutExit();
			rc = audoutInitialize();
			channels = 2;
		}
	}
	if (R_SUCCEEDED(rc))
		rc = audoutStartAudioOut();
	if (R_FAILED(rc)) {
		host_log("gx: sound: the output does not open again (%#x)\n", rc);
		audoutExit();
		return 0;
	}
	host_log("gx: sound: playing on %d channels\n", channels);
	return channels;
}

/* What the system is done with is ours again. By asking, not by waiting for
 * its event: that one is of libounce's own output, see audio_output(). */
static void audio_released(void)
{
	AudioOutBuffer *released;
	u32 count = 0;

	if (audio_pending && R_SUCCEEDED(audoutGetReleasedAudioOutBuffer(&released, &count)))
		audio_pending -= count;
}

/* Until no more than so many chunks are left to play, or for a while: an
 * output that is gone (undocked) plays nothing any more. */
static void audio_wait(int left)
{
	u64 since = host_now_ns();

	for (audio_released(); audio_pending > left && host_now_ns() - since < 200000000ULL; audio_released())
		svcSleepThread(2000000ULL);
}

static void audio_feed(void *arg)
{
	static AudioOutBuffer buffers[AUDIO_CHUNKS];
	static s32 mix[AUDIO_CHUNK * SOUND_CHANNELS];
	int next = 0, open = 2, refused = 0;

	for (int i = 0; i < AUDIO_CHUNKS; i++)
		buffers[i].buffer = aligned_alloc(0x1000, AUDIO_CHUNK * SOUND_CHANNELS * 2);
	console_channels();             /* for the log, also without a film */
	for (;;) {
		u64 have = 0;
		s16 *out = buffers[next].buffer;
		int channels = 2, peak = 0;

		audio_released();
		mutexLock(&audio_lock);
		for (int s = 0; s < AUDIO_STREAMS; s++) {
			struct audio_stream *st = &audio_streams[s];

			if (!st->used || st->paused || st->written == st->taken)
				continue;
			if (st->written - st->taken > have)
				have = st->written - st->taken;
			if (st->channels > channels)
				channels = st->channels;
		}
		if (!have && !audio_pending) {
			condvarWait(&audio_more, &audio_lock);
			mutexUnlock(&audio_lock);
			continue;
		}
		/* A whole chunk, or what there is when nothing else is left to
		 * play (the end of a sound). */
		if (!out || !(have >= AUDIO_CHUNK || (have && !audio_pending))) {
			mutexUnlock(&audio_lock);
			svcSleepThread(2000000ULL);
			continue;
		}
		if (channels != 2 && (refused || console_channels() < channels))
			channels = 2;
		if (channels != open) {
			mutexUnlock(&audio_lock);
			audio_wait(0);
			open = audio_output(channels);
			if (!open)
				svcSleepThread(1000000000ULL);
			else if (open != channels)
				refused = 1;
			continue;
		}
		if (have > AUDIO_CHUNK)
			have = AUDIO_CHUNK;
		/* Every stream's frames added up; one with fewer than the others
		 * gives what it has (it is late, or ending). */
		memset(mix, 0, have * open * 4);
		for (int s = 0; s < AUDIO_STREAMS; s++) {
			struct audio_stream *st = &audio_streams[s];
			u64 n = st->used && !st->paused ? st->written - st->taken : 0;

			if (n > have)
				n = have;
			for (u64 i = 0; i < n; i++)
				sound_add(mix + i * open, open, st->ring + (st->taken + i) % AUDIO_RING * st->channels, st->channels);
			st->taken += n;
		}
		/* Already: gx_audio_stream_queued() would take these frames for
		 * played until the system has them, and a player its clock for
		 * a fiftieth of a second ahead. */
		audio_pending++;
		mutexUnlock(&audio_lock);
		for (u64 i = 0; i < have * open; i++) {
			out[i] = sound_clip(mix[i]);
			peak = out[i] > peak ? out[i] : -out[i] > peak ? -out[i] : peak;
		}
		memset(out + have * open, 0, (AUDIO_CHUNK - have) * open * 2);
		/* Heard: not all but silence (a stream kept open plays zeros). */
		if (peak > 64)
			__atomic_store_n(&last_heard, host_now_ns(), __ATOMIC_RELAXED);
		say_loudness(have, peak);

		buffers[next].next = NULL;
		buffers[next].buffer_size = AUDIO_CHUNK * open * 2;
		buffers[next].data_size = AUDIO_CHUNK * open * 2;
		buffers[next].data_offset = 0;
		if (R_FAILED(audoutAppendAudioOutBuffer(&buffers[next]))) {
			audio_pending--;
			svcSleepThread(10000000ULL);
			continue;
		}
		next = (next + 1) % AUDIO_CHUNKS;
		audio_wait(AUDIO_AHEAD - 1);
	}
}

/* A stream, by its number (gx_audio_stream_open()'s), or -1. */
long gx_audio_stream_open(long rate, long channels)
{
	static Thread thread;
	Result rc = 0;
	long id = -1;

	if (rate != 48000 || (channels != 2 && channels != SOUND_CHANNELS)) {
		host_log("gx: audio: %ld Hz on %ld channels is not what the console plays\n", rate, channels);
		return -1;
	}
	mutexLock(&audio_lock);
	if (!audio_started) {
		rc = audoutInitialize();
		if (R_SUCCEEDED(rc))
			rc = audoutStartAudioOut();
		if (R_SUCCEEDED(rc))
			rc = threadCreate(&thread, audio_feed, NULL, NULL, 0x8000, 0x2B, -2);
		if (R_SUCCEEDED(rc)) {
			svcSetThreadCoreMask(thread.handle, -3, cores);
			know_thread(thread.handle, "audio");
			rc = threadStart(&thread);
		}
		audio_started = R_SUCCEEDED(rc);
	}
	for (int s = 0; s < AUDIO_STREAMS && audio_started && id < 0; s++)
		if (!audio_streams[s].used) {
			audio_streams[s].used = 1;
			audio_streams[s].paused = 0;
			audio_streams[s].channels = channels;
			audio_streams[s].written = audio_streams[s].taken = 0;
			id = s;
		}
	mutexUnlock(&audio_lock);
	if (R_FAILED(rc))
		host_log("gx: audio: no output (%#x)\n", rc);
	else if (id < 0)
		host_log("gx: audio: no stream left (%d playing)\n", AUDIO_STREAMS);
	else
		host_log("gx: audio: stream %ld playing, %ld channels\n", id, channels);
	return id;
}

long gx_audio_stream_write(long id, const void *frames, long count)
{
	const s16 *samples = frames;
	struct audio_stream *st;
	u64 room;

	if (id < 0 || id >= AUDIO_STREAMS)
		return -1;
	st = &audio_streams[id];
	mutexLock(&audio_lock);
	room = AUDIO_RING - (st->written - st->taken);
	if ((u64)count > room)
		count = room;
	for (long i = 0; i < count; i++)
		memcpy(st->ring + (st->written + i) % AUDIO_RING * st->channels, samples + i * st->channels, st->channels * 2);
	st->written += count;
	condvarWakeOne(&audio_more);
	mutexUnlock(&audio_lock);
	return count;
}

long gx_audio_stream_queued(long id)
{
	long queued;

	if (id < 0 || id >= AUDIO_STREAMS)
		return 0;
	mutexLock(&audio_lock);
	queued = (long)(audio_streams[id].written - audio_streams[id].taken) + (long)audio_pending * AUDIO_CHUNK;
	mutexUnlock(&audio_lock);
	return queued;
}

/* What is not played yet is not to be: the ring is emptied, the chunks the
 * system has are short enough to let them go. */
void gx_audio_stream_drop(long id)
{
	if (id < 0 || id >= AUDIO_STREAMS)
		return;
	mutexLock(&audio_lock);
	audio_streams[id].taken = audio_streams[id].written;
	mutexUnlock(&audio_lock);
}

void gx_audio_stream_pause(long id, long paused)
{
	if (id < 0 || id >= AUDIO_STREAMS)
		return;
	mutexLock(&audio_lock);
	audio_streams[id].paused = paused != 0;
	condvarWakeOne(&audio_more);
	mutexUnlock(&audio_lock);
}

void gx_audio_stream_close(long id)
{
	if (id < 0 || id >= AUDIO_STREAMS)
		return;
	mutexLock(&audio_lock);
	audio_streams[id].taken = audio_streams[id].written;
	audio_streams[id].used = 0;
	mutexUnlock(&audio_lock);
	host_log("gx: audio: stream %ld closed\n", id);
}

/* The one stream of a guest libasound from before there were several. */
static long audio_legacy = -1;

static long gx_audio_open(long rate, long channels)
{
	if (audio_legacy < 0)
		audio_legacy = gx_audio_stream_open(rate, channels);
	return audio_legacy < 0 ? -1 : 0;
}

static long gx_audio_write(const s16 *frames, long count)
{
	return gx_audio_stream_write(audio_legacy, frames, count);
}

static long gx_audio_queued(void)
{
	return gx_audio_stream_queued(audio_legacy);
}

static void gx_audio_drop(void)
{
	gx_audio_stream_drop(audio_legacy);
}

static void gx_audio_close(void)
{
	/* The old libasound closes at each snd_pcm_close() and opens again
	 * with its next stream: the stream stays, emptied. */
	gx_audio_stream_drop(audio_legacy);
}

static void *host_symbol_find(const char *name)
{
	static const struct {
		const char *name;
		void *fn;
	} ours[] = {
		{ "eglGetDisplay", gl_get_display },
		{ "eglGetPlatformDisplay", gl_get_platform_display },
		{ "eglGetPlatformDisplayEXT", gl_get_platform_display },
		{ "eglQueryDevicesEXT", gl_query_devices },
		{ "eglQueryDeviceStringEXT", gl_query_device_string },
		{ "eglQueryDeviceAttribEXT", gl_query_device_attrib },
		{ "eglCreateWindowSurface", gl_create_window_surface },
		{ "eglCreatePlatformWindowSurface", gl_create_window_surface },
		{ "eglCreatePlatformWindowSurfaceEXT", gl_create_window_surface },
		{ "eglQuerySurface", gl_query_surface },
		{ "eglTerminate", gl_terminate },
		{ "eglSwapBuffers", gl_swap_buffers },
		{ "eglDestroySurface", gl_destroy_surface },
		{ "eglGetCurrentSurface", gl_get_current_surface },
		{ "eglSurfaceAttrib", gl_surface_attrib },
		{ "eglSwapBuffersWithDamageKHR", gl_swap_buffers_with_damage },
		{ "eglSwapBuffersWithDamageEXT", gl_swap_buffers_with_damage },
		{ "eglInitialize", gl_initialize },
		{ "eglChooseConfig", gl_choose_config },
		{ "eglCreateContext", gl_create_context },
		{ "eglDestroyContext", gl_destroy_context },
		{ "eglCreatePbufferSurface", gl_create_pbuffer_surface },
		{ "eglMakeCurrent", gl_make_current },
		{ "glDebugMessageCallback", gl_debug_message_callback },
		{ "glDebugMessageCallbackKHR", gl_debug_message_callback },
		{ "glTexStorage2D", gl_tex_storage_2d },
		{ "glTexImage2D", gl_tex_image_2d },
#ifdef __SWITCH2__
		{ "glGetInternalformativ", gl_get_internalformativ },
#endif
	};

	if (!strcmp(name, "gx_start_say"))
		return gx_start_say;
	if (!strcmp(name, "gx_start_ask"))
		return gx_start_ask;
	if (!strcmp(name, "gx_audio_stream_open"))
		return gx_audio_stream_open;
	if (!strcmp(name, "gx_audio_stream_write"))
		return gx_audio_stream_write;
	if (!strcmp(name, "gx_audio_stream_queued"))
		return gx_audio_stream_queued;
	if (!strcmp(name, "gx_audio_stream_drop"))
		return gx_audio_stream_drop;
	if (!strcmp(name, "gx_audio_stream_pause"))
		return gx_audio_stream_pause;
	if (!strcmp(name, "gx_audio_stream_close"))
		return gx_audio_stream_close;
	if (!strcmp(name, "gx_audio_open"))
		return gx_audio_open;
	if (!strcmp(name, "gx_audio_write"))
		return gx_audio_write;
	if (!strcmp(name, "gx_audio_queued"))
		return gx_audio_queued;
	if (!strcmp(name, "gx_audio_drop"))
		return gx_audio_drop;
	if (!strcmp(name, "gx_audio_close"))
		return gx_audio_close;
	if (!strncmp(name, "gx_video_", 9))
		return video_symbol(name);
	if (!strncmp(name, "gx_picture_", 11))
		return picture_symbol(name);
	if (strncmp(name, "egl", 3) && strncmp(name, "gl", 2))
		return NULL;
	glwin_init(&gl_host);
	for (size_t i = 0; i < sizeof(ours) / sizeof(ours[0]); i++)
		if (!strcmp(name, ours[i].name))
			return ours[i].fn;
	for (const struct gx_gl_entry *e = gx_gl_table; e->name; e++)
		if (!strcmp(name, e->name))
			return (void *)e->fn;
	{
		void *fn = (void *)eglGetProcAddress(name);

		/* An EGL function the driver does not have (GL ones are many). */
		if (!fn && !strncmp(name, "egl", 3))
			host_log("gx: gl: the driver has no %s\n", name);
		return fn;
	}
}

/*
 * Calls named in the log as the guest makes them, while gx_hostcall_tracing
 * is set (tramp.S calls gx_hostcall_trace() before each): on the Switch 2 a
 * fault ends the process without a word, and the last line says what it was
 * in. The names are those of what host_symbol() handed out.
 */
volatile int gx_hostcall_tracing;
static struct {
	void *fn;
	char *name;
} handed[3072];
static int handed_count;
static Mutex handed_lock;

void *host_symbol(const char *name)
{
	void *fn = host_symbol_find(name);

	if (fn) {
		mutexLock(&handed_lock);
		if (handed_count < (int)(sizeof(handed) / sizeof(handed[0])) &&
		    (handed[handed_count].name = strdup(name)))
			handed[handed_count++].fn = fn;
		mutexUnlock(&handed_lock);
	}
	return fn;
}

void gx_hostcall_trace(void *fn)
{
	static void *last;
	static unsigned repeated, lines;
	const char *name = "?";

	if (fn == last) {
		repeated++;
		return;
	}
	for (int i = 0; i < handed_count; i++)
		if (handed[i].fn == fn) {
			name = handed[i].name;
			break;
		}
	host_log("gx: call %s (%p) on %p, after %u more of the one before\n", name, fn,
		 (void *)threadGetSelf(), repeated);
	sync_log();
	last = fn;
	repeated = 0;
	/* Enough to see where it stops, not a whole session's worth. */
	if (++lines > 6000) {
		gx_hostcall_tracing = 0;
		host_log("gx: no more calls traced\n");
	}
}

/* ---------- network ---------- */


/* The device has to exist before the kernel starts. Returns its id, or a
 * negative value: the guest then runs without a network. */
static int net_add(void)
{
	u32 addr = 0, mask = 0, gateway = 0, dns = 0, dns2 = 0;
	struct lkl_netdev_args args;
	struct lkl_netdev *nd;
	static uint8_t mac[6];
	int id, resolvers;

	{
		/* More room than libnx asks for by default: the system gives
		 * out sockets from a store whose size comes from these numbers,
		 * and a browser wants a hundred where the default gave about
		 * twenty (ENOBUFS after that). Small buffers for each socket to
		 * start with, which the NAT's own make up for, and a store
		 * sized for large ones. */
		SocketInitConfig config = *socketGetDefaultInitConfig();
		Result rc;

		config.tcp_tx_buf_size = 0x4000;
		config.tcp_rx_buf_size = 0x8000;
		config.tcp_tx_buf_max_size = 0x100000;
		config.tcp_rx_buf_max_size = 0x400000;   /* nat.c's TCP_LARGE fits in */
		config.sb_efficiency = 8;
		rc = socketInitialize(&config);
		if (R_FAILED(rc)) {
			host_log("gx: no sockets with room for a browser (%#x): the usual ones\n", rc);
			rc = socketInitializeDefault();
		}
		if (R_FAILED(rc)) {
			host_log("gx: no sockets, no network\n");
			return -1;
		}
	}
	if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
		nifmGetCurrentIpConfigInfo(&addr, &mask, &gateway, &dns, &dns2);
		nifmExit();
	}
	resolvers = !!dns + !!dns2;
	if (!dns)
		dns = inet_addr("1.1.1.1");
	nd = nat_create(dns, dns2, mac);
	memset(&args, 0, sizeof(args));
	args.mac = mac;
	id = nd ? lkl_netdev_add(nd, &args) : -1;
	host_log("gx: network device %d, %d resolvers from the console\n", id, resolvers);
	if (profiling)
		log_server_start();
	return id;
}

static void net_up(int id)
{
	int ifindex = lkl_netdev_get_ifindex(id);
	int ret = ifindex < 0 ? ifindex : lkl_if_up(ifindex);

	lkl_if_up(1); /* lo */
	if (!ret)
		ret = lkl_if_set_ipv4(ifindex, htonl(NAT_GUEST), NAT_PREFIX);
	if (!ret)
		ret = lkl_set_ipv4_gateway(htonl(NAT_GATEWAY));
	if (ret)
		host_log("gx: cannot configure the network (%d)\n", ret);
}

/* ---------- crash report ---------- */

alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

static void report_address(const char *label, uint64_t addr)
{
	uint64_t base = 0;
	int kind = gmem_describe(addr, &base);

	if (kind == 2)
		host_log("  %s %#lx (image at %#lx, offset %#lx)\n", label, (unsigned long)addr,
			 (unsigned long)base, (unsigned long)(addr - base));
	else
		host_log("  %s %#lx (%s)\n", label, (unsigned long)addr,
			 kind ? "guest memory" : "host");
}

/* Runs on the faulting thread, which never leaves: the screen and the log
 * stay readable until + is pressed. */
/* Called by the exception entry (nx/exception.S) for memory that refused a
 * jump or an access, on the stack of the thread it happened to: returns
 * whether the thread is to try again. */
/*
 * A fault in memory the guest may use as it did, which the kernel had out of
 * the way for a moment: another thread was mapping it or memory next to it
 * again (memory that turns from data to code is unmapped and mapped back, and
 * when the kernel changes how a range is mapped it may first take away the
 * whole larger block around it, as the processor requires). Seen on hardware
 * as a crash at a page the kernel then said was executable, once in code just
 * compiled and once in the browser's own. The thread waits for the page to be
 * back and tries again; a fault that keeps coming back at the same place is a
 * real one.
 */
static __thread u64 last_transient_addr;
static __thread int transient_count;

static int transient_fault(u64 addr, int exec)
{
	int state = gmem_page_state(addr);

	/* In use and there for the guest, with what the access needs. */
	if (state < 0 || (state & 0xc0) != 0xc0 || !(state & (exec ? GX_PROT_EXEC : GX_PROT_READ)))
		return 0;
	if (addr == last_transient_addr && ++transient_count > 20)
		return 0;
	if (addr != last_transient_addr) {
		last_transient_addr = addr;
		transient_count = 1;
	}
	for (int i = 0; i < 200; i++) {
		MemoryInfo info = { 0 };
		u32 page_info;

		if (R_SUCCEEDED(svcQueryMemory(&info, &page_info, addr)) &&
		    (info.perm & (exec ? Perm_X : Perm_R)))
			return 1;
		svcSleepThread(100000ULL);
	}
	return 0;
}

int gx_nx_fault(u64 addr, int exec)
{
	static int said, said_transient;
	int fixed = gmem_fault(addr, exec);

	if (!fixed && transient_fault(addr, exec)) {
		if (said_transient < 8 && __atomic_fetch_add(&said_transient, 1, __ATOMIC_SEQ_CST) < 8)
			host_log("gx: a %s at %#lx found the page being mapped again; tried again\n",
				 exec ? "jump" : "read or write", (unsigned long)addr);
		return 1;
	}

	/* The first ones, to tell in the log how far this got. */
	if (fixed && said < 4 && __atomic_fetch_add(&said, 1, __ATOMIC_SEQ_CST) < 4) {
		host_log("gx: compiled code: %s at %#lx\n", exec ? "a jump" : "a write",
			 (unsigned long)addr);
		sync_log();
	}
	return fixed;
}

void __libnx_exception_handler(ThreadExceptionDump *ctx)
{
	static int reported;

	/* The first few: one fault can hide another that came after it. */
	if (__atomic_fetch_add(&reported, 1, __ATOMIC_SEQ_CST) < 3) {
		/* The thread may have died holding the lock; do without it then. */
		if (!mutexTryLock(&print_lock))
			mutexInit(&print_lock);
		else
			mutexUnlock(&print_lock);
		host_log("\ngx: fault, exception %#x%s\n", ctx->error_desc,
			 gmem_describe(ctx->pc.x, &(uint64_t){ 0 }) ? "" : " in the host");
		/* For addresses in the host: gx.map has them from this base. */
		host_log("  gx is loaded at %p\n", _start);
		report_address("pc ", ctx->pc.x);
		report_address("lr ", ctx->lr.x);
		host_log("  far %#lx\n  sp  %#lx\n  esr %#x (tried %d times at this address)\n",
			 (unsigned long)ctx->far.x, (unsigned long)ctx->sp.x, ctx->esr,
			 ctx->far.x == last_transient_addr ? transient_count : 0);
		{
			/* What the guest's memory and the kernel each say of the
			 * page: a fault in memory that is writable and executable
			 * by turns should have been turned around. */
			MemoryInfo info = { 0 };
			u32 page_info;

			svcQueryMemory(&info, &page_info, ctx->far.x);
			host_log("  page state %#x; for the kernel, type %#x, permission %#x, %#lx+%#lx\n",
				 gmem_page_state(ctx->far.x), info.type, info.perm,
				 (unsigned long)info.addr, (unsigned long)info.size);
		}
		for (int i = 0; i < 9; i++)
			host_log("  x%d  %#lx\n", i, (unsigned long)ctx->cpu_gprs[i].x);
		{
			/* Whose thread: a guest's (its name), or the host's own
			 * (the kernel's, the disk's, the display's...). */
			Handle me = threadGetCurHandle();
			const char *name = "the host's";
			Thread *self_thread = threadGetSelf();

			for (int i = 0; i < GX_MAX_THREADS; i++)
				if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread &&
				    gx_tp_tab[i].thread->host_id == me)
					name = gx_tp_tab[i].thread->name;
			for (int i = 0; i < MAX_KNOWN; i++)
				if (known[i].handle == me && name[0] == 't')
					name = known[i].what;
			if (self_thread)
				host_log("  stack %p+%#lx\n", self_thread->stack_mirror,
					 (unsigned long)self_thread->stack_sz);
			uint64_t fp = ctx->fp.x;

			host_log("  thread %#x (%s); called from:", me, name);
			/* The frames, as far as they look like frames: offsets
			 * in gx.map for the host's code. */
			for (int i = 0; i < 8 && fp && !(fp & 7) && fp - ctx->sp.x < (1UL << 20); i++) {
				uint64_t lr = ((uint64_t *)fp)[1];

				host_log(" %#lx", (unsigned long)(lr - (uint64_t)_start));
				fp = ((uint64_t *)fp)[0];
			}
			host_log("\n");
		}
		host_log("Press + to quit.\n");
		sync_log();
		finished = 1;
		crashed = 1;
	}
	for (;;)
		svcSleepThread(1000000000ULL);
}

/* ---------- the root filesystem ---------- */

/* Images on the SD card as disks of the kernel. The root is too big to copy into
 * memory and only read; the profile is the guest's /root and is written: what
 * the app keeps from one run to the next. They are used with the file system's
 * own calls: no stdio buffer to copy through, to seek in and to lose with the
 * program, and no lock, so that the kernel's requests do not wait on each
 * other. */
static FsFile root_image, profile_image;
static struct lkl_disk root_disk = { .handle = &root_image };
static struct lkl_disk profile_disk = { .handle = &profile_image };

static int image_open(FsFile *image, const char *path, u32 mode)
{
	FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");

	return sd && R_SUCCEEDED(fsFsOpenFile(sd, path + strlen("sdmc:"), mode, image));
}

/* As large as the profile's image has to be, for Stremio's app, its package
 * while it is unpacked, and what the app keeps. The one in the download is
 * smaller, and so are those of older versions, which have a sign-in to keep. */
#define PROFILE_SIZE (400L << 20)
static int profile_mounted;
/* Once the kernel has started: nothing may ask it anything before (the
 * watchdog did, while a first profile was being unpacked, and crashed on the
 * kernel's lock, which did not exist yet). */
static volatile int kernel_running;

static int image_capacity(struct lkl_disk disk, unsigned long long *res)
{
	s64 size = 0;
	Result rc = fsFileGetSize(disk.handle, &size);

	*res = size;
	return R_FAILED(rc) ? -1 : 0;
}

/* What the card costs: bytes read and the time spent reading them. */
static uint64_t disk_read_ns, disk_read_bytes, disk_reads;

/* A read in one, however many pieces of memory it is for: each is a request to
 * the system and to the card. A write is of one piece (lkl/virtio_blk.c). */
static int image_request(struct lkl_disk disk, struct lkl_blk_req *req)
{
	static __thread struct { void *data; size_t size; } whole;
	uint64_t t0 = host_now_ns(), done = 0;
	size_t len = 0;
	char *all, *at;
	Result rc;

	if (req->type == LKL_DEV_BLK_TYPE_WRITE) {
		rc = fsFileWrite(disk.handle, req->sector * 512, req->buf[0].iov_base, req->buf[0].iov_len, FsWriteOption_None);
		return R_FAILED(rc) ? LKL_DEV_BLK_STATUS_IOERR : LKL_DEV_BLK_STATUS_OK;
	}
	if (req->type != LKL_DEV_BLK_TYPE_READ)
		return LKL_DEV_BLK_STATUS_UNSUP;
	for (int i = 0; i < req->count; i++)
		len += req->buf[i].iov_len;
	if (req->count > 1 && whole.size < len) {
		free(whole.data);
		whole.data = memalign(0x1000, len);
		whole.size = whole.data ? len : 0;
		if (!whole.data)
			return LKL_DEV_BLK_STATUS_IOERR;
	}
	all = at = req->count > 1 ? whole.data : req->buf[0].iov_base;
	rc = fsFileRead(disk.handle, req->sector * 512, all, len, FsReadOption_None, &done);
	for (int i = 0; i < req->count && req->count > 1; at += req->buf[i++].iov_len)
		memcpy(req->buf[i].iov_base, at, req->buf[i].iov_len);
	__atomic_add_fetch(&disk_read_bytes, done, __ATOMIC_RELAXED);
	__atomic_add_fetch(&disk_reads, 1, __ATOMIC_RELAXED);
	__atomic_add_fetch(&disk_read_ns, host_now_ns() - t0, __ATOMIC_RELAXED);
	return R_FAILED(rc) || done != len ? LKL_DEV_BLK_STATUS_IOERR : LKL_DEV_BLK_STATUS_OK;
}

/* The kernel notes in the image that it found errors in it (EXT4_ERROR_FS). */
static int profile_damaged(void)
{
	uint8_t magic_state[4];   /* s_magic and s_state of the superblock */
	u64 done = 0;

	return serviceIsActive(&profile_image.s) &&
	       R_SUCCEEDED(fsFileRead(&profile_image, 1024 + 0x38, magic_state, 4, FsReadOption_None, &done)) &&
	       done == 4 && magic_state[0] == 0x53 && magic_state[1] == 0xef && (magic_state[2] & 2);
}

/* The guest's home: /root is the profile's image, and in it a browser's
 * downloads are a folder of the card (hostfs_nx.c), seen and copied from it as
 * they are. */
#define SD_DIR "/switch/nx2-stremio"
static char old_profile_path[512];

static void mount_home(int disk)
{
	int err = -1;

	if (disk >= 0) {
		/* Before the root is the root: its /root is where the profile
		 * goes, and the device's name cannot be made on a root that is
		 * read-only. */
		static const char profile_node[] = "/gx-profile-disk";
		long args[6] = { LKL_AT_FDCWD, (long)profile_node, LKL_S_IFBLK | 0600 };
		uint32_t dev = 0;

		err = lkl_get_virtio_blkdev(disk, 0, &dev);
		args[3] = dev;
		if (!err)
			err = lkl_syscall(__lkl__NR_mknodat, args);
		/* A new file's contents go out with the journal's next commit (5 s),
		 * not up to half a minute later: closing the app ends this kernel
		 * too, and left such files empty, the sign-in among them. */
		if (!err)
			err = lkl_sys_mount((char *)profile_node, "/gx-root/root", "ext4", 0, "nodelalloc");
		if (err)
			host_log("gx: cannot mount %s (%d): nothing will be kept\n", old_profile_path, err);
		else
			host_log("gx: what is to last is kept in %s\n", old_profile_path);
		if (!err)
			gx_fill_disk("/gx-root/root", &profile_disk);
	}
	profile_mounted = !err;
	if (err && lkl_sys_mount("tmpfs", "/gx-root/root", "tmpfs", 0, "size=32m,mode=0755"))
		host_log("gx: no /root in memory either\n");

	/* The downloads: a folder of the card (hostfs_nx.c), over the image. */
	if (browser) {
		hostfs_nx_mkdirs(SD_DIR "/Downloads");
		lkl_sys_mkdir("/gx-root/root/Downloads", 0755);
		err = lkl_sys_mount("none", "/gx-root/root/Downloads", "hostfs", 0,
				    (void *)(SD_DIR "/Downloads" + 1));
		if (err)
			host_log("gx: cannot mount the downloads folder (%d)\n", err);
		else
			host_log("gx: downloads go to sdmc:" SD_DIR "/Downloads\n");
	}

	/* The whole card, read only: where the files a page asks for are taken
	 * from (the file picker, overlay.c), and Stremio's package if it was
	 * put there (stremio-start). Nothing is read of it until then. */
	lkl_sys_mkdir("/gx-root/root/SD", 0755);
	err = lkl_sys_mount("none", "/gx-root/root/SD", "hostfs", 1 /* MS_RDONLY */, (void *)"");
	if (err)
		host_log("gx: cannot show the SD card to the program (%d)\n", err);
}

/*
 * Chromium draws its own title bar buttons (minimize, maximize, close) unless
 * its "Use system title bar and borders" setting is on; then it leaves the
 * frame to the compositor, which here draws none: the window is the screen
 * and cannot be minimized or closed but from the overlay. The setting is
 * turned on in the profile, unless it has been set already (by the user, in
 * Chromium's settings, whichever way).
 */
static void system_title_bar(void)
{
	static const char path[] = "/root/profile/Default/Preferences", fresh[] = "/root/profile/Default/Preferences.gx";
	static const char setting[] = "\"custom_chrome_frame\":false";
	struct lkl_stat st;
	char *text, *out, *at;
	long n = 0;
	int fd;

	if (lkl_sys_stat(path, &st)) {
		/* A new profile: Chromium fills in the rest. */
		lkl_sys_mkdir("/root/profile", 0700);
		lkl_sys_mkdir("/root/profile/Default", 0700);
		fd = lkl_sys_open(path, LKL_O_WRONLY | LKL_O_CREAT | LKL_O_EXCL, 0600);
		if (fd >= 0) {
			lkl_sys_write(fd, "{\"browser\":{\"custom_chrome_frame\":false}}", 41);
			lkl_sys_close(fd);
		}
		return;
	}
	if (st.st_size <= 2 || st.st_size > (16 << 20) || !(text = malloc(st.st_size + 1)))
		return;
	fd = lkl_sys_open(path, LKL_O_RDONLY, 0);
	while (fd >= 0 && n < st.st_size) {
		long got = lkl_sys_read(fd, text + n, st.st_size - n);

		if (got <= 0)
			break;
		n += got;
	}
	if (fd >= 0)
		lkl_sys_close(fd);
	text[n] = 0;
	if (n != st.st_size || text[0] != '{' || strstr(text, "\"custom_chrome_frame\"") ||
	    !(out = malloc(n + 64))) {
		free(text);
		return;
	}
	/* Into the "browser" object if there is one, else a new one at the top. */
	at = strstr(text, "\"browser\":{");
	if (at) {
		at += strlen("\"browser\":{");
		n = snprintf(out, n + 64, "%.*s%s%s%s", (int)(at - text), text, setting, *at == '}' ? "" : ",", at);
	} else {
		n = snprintf(out, n + 64, "{\"browser\":{%s}%s%s", setting, text[1] == '}' ? "" : ",", text + 1);
	}
	fd = lkl_sys_open(fresh, LKL_O_WRONLY | LKL_O_CREAT | LKL_O_TRUNC, 0600);
	if (fd >= 0) {
		int whole = lkl_sys_write(fd, out, n) == n;

		lkl_sys_close(fd);
		if (whole && !lkl_sys_rename(fresh, path))
			host_log("gx: Chromium is told to leave the title bar to us\n");
		else
			lkl_sys_unlink(fresh);
	}
	free(out);
	free(text);
}

/* A browser leaves these in its profile to say it is running, and takes them
 * away when it ends as it should; here it never does, it is ended. */
static void unlock_profile(void)
{
	lkl_sys_unlink("/root/profile/SingletonLock");
	lkl_sys_unlink("/root/profile/SingletonCookie");
	lkl_sys_unlink("/root/profile/SingletonSocket");
}

/* Under the name LKL's disk code looks for its default operations. */
struct lkl_dev_blk_ops lkl_dev_blk_ops = {
	.get_capacity = image_capacity,
	.request = image_request,
};

/* What a program expects around its files, whatever the root is made of. The
 * mount points have to exist already when the root is a read-only image. */
static void populate_root(void)
{
	static const char *const dirs[] = { "/proc", "/sys", "/dev", "/tmp", "/run", "/root" };
	static const struct {
		const char *path;
		int minor;
	} nodes[] = {
		{ "/dev/null", 3 }, { "/dev/zero", 5 }, { "/dev/full", 7 },
		{ "/dev/random", 8 }, { "/dev/urandom", 9 },
	};

	for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
		lkl_sys_mkdir(dirs[i], 0755);
	lkl_sys_mount("proc", "/proc", "proc", 0, NULL);
	lkl_sys_mount("sysfs", "/sys", "sysfs", 0, NULL);
	/* "tmpfs" is ramfs in a kernel without an MMU. */
	lkl_sys_mount("tmpfs", "/dev", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/tmp", "tmpfs", 0, NULL);
	lkl_sys_mount("tmpfs", "/run", "tmpfs", 0, NULL);
	if (!profile_mounted)
		lkl_sys_mount("tmpfs", "/root", "tmpfs", 0, NULL);
	lkl_sys_mkdir("/dev/shm", 01777);
	for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++)
		lkl_sys_mknod(nodes[i].path, LKL_S_IFCHR | 0666, 1 << 8 | nodes[i].minor);
	gx_seed_random();
}

/* ---------- files out of the guest ---------- */

/*
 * The screen once the console has given it up: one picture at a time, drawn
 * as a texture over the whole of it. With GLES like the guest's own graphics:
 * a plain libnx framebuffer made after the console is gone fails on its first
 * frame (seen on hardware). All of it happens on the thread that calls
 * screen_show() first.
 */
static EGLDisplay screen_display;
static EGLSurface screen_surface;
static GLint screen_blue_first, screen_see_through, screen_enlarged;
static GLuint screen_program;
static GLuint screen_textures[3];   /* the window, and the video's Y and UV */
static EGLint window_width = 1280, window_height = 720;
static int screen_ready;

static GLuint screen_link(const char *head, const char *vertex_source, const char *fragment_source)
{
	const char *sources[2][2] = { { head, vertex_source }, { head, fragment_source } };
	GLuint program = glCreateProgram();
	GLint linked = 0;

	for (int i = 0; i < 2; i++) {
		GLuint shader = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);

		glShaderSource(shader, 2, sources[i], NULL);
		glCompileShader(shader);
		glAttachShader(program, shader);
	}
	glBindAttribLocation(program, 0, "p");
	glLinkProgram(program);
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if (!linked) {
		char why[256] = "";

		glGetProgramInfoLog(program, sizeof(why), NULL, why);
		host_log("gx: a program for the screen does not link: %s\n", why);
	}
	return program;
}

/* A texture at t. Enlarged (z is its size then, else 0) it follows a curve
 * through four of its dots each way (Catmull-Rom) and not a straight
 * line through two, which makes text and films soft on a TV of 4K. The
 * two in the middle are had with one look: nine looks, not sixteen. */
#define ENLARGE \
	"vec4 row(sampler2D s, vec3 x, float y, vec3 w) {\n" \
	"	return texture2D(s, vec2(x.x, y)) * w.x + texture2D(s, vec2(x.y, y)) * w.y + texture2D(s, vec2(x.z, y)) * w.z;\n" \
	"}\n" \
	"vec4 look(sampler2D s, vec2 t, vec2 z) {\n" \
	"	if (z.x == 0.0)\n" \
	"		return texture2D(s, t);\n" \
	"	vec2 f = fract(t * z - 0.5), a = t * z - f;\n" \
	"	vec2 w0 = f * (f * (1.0 - 0.5 * f) - 0.5), w3 = f * f * (0.5 * f - 0.5), w = 1.0 - w0 - w3;\n" \
	"	vec2 t0 = (a - 1.0) / z, t1 = (a + f * (0.5 + f * (2.0 - 1.5 * f)) / w) / z, t3 = (a + 2.0) / z;\n" \
	"	vec3 x = vec3(t0.x, t1.x, t3.x), wx = vec3(w0.x, w.x, w3.x);\n" \
	"	return clamp(row(s, x, t0.y, wx) * w0.y + row(s, x, t1.y, wx) * w.y + row(s, x, t3.y, wx) * w3.y, 0.0, 1.0);\n" \
	"}\n"
/* The video, at a place given by its left, bottom, right and top edge, turned
 * back by w to where its picture is. With HDR the whole screen, and t is
 * outside of 0 to 1 where the video is not. */
static const char video_vertex_source[] =
	"attribute vec2 p; uniform vec4 r; uniform mat2 w; varying highp vec2 t;\n"
	"#ifdef HDR\n"
	"varying highp vec2 ts;\n"
	"void main() {\n"
	"	vec2 v = (2.0 * p - r.xy - r.zw) / (r.zw - r.xy);\n"
	"	t = w * vec2(v.x, -v.y) * 0.5 + 0.5;\n"
	"	ts = vec2(p.x, -p.y) * 0.5 + 0.5;\n"
	"	gl_Position = vec4(p, 0.0, 1.0);\n"
	"}\n"
	"#else\n"
	"void main() { t = w * vec2(p.x, -p.y) * 0.5 + 0.5; gl_Position = vec4(mix(r.xy, r.zw, p * 0.5 + 0.5), 0.0, 1.0); }\n"
	"#endif\n";
/* k says how the colours are coded: 0 as the screen shows them, 1 as PQ
 * (HDR10), 2 as HLG, 3 with a TV's gamma. All but 0 are made light first,
 * of which 1 is the white of an ordinary picture (203 nits, ITU-R
 * BT.2408), brought into the screen's colours with g, and what is
 * brighter than the screen can be (peak) is pressed together: it stays as it
 * is up to 0.6 of that, and 1000 nits (h, of 0.6 to 1) become the peak, if
 * they are more than that.
 * With DOVI, for Dolby Vision's profile 5, struct dovi says how Y, U and V are
 * bent before m; its numbers count the ends of 10 bits, a picture's those of 8.
 * With HDR the whole screen is made at once, the window s over the video: what
 * it writes is not colours but the bits of RGB10A2, which the GPU cannot blend.
 * They are blended as on a screen without HDR, with a gamma of 2.2, and then
 * coded as PQ, where 1 becomes the screen's white. */
static const char video_fragment_source[] =
	"precision highp float; uniform sampler2D y, c; uniform mat3 m, g; uniform vec3 o; uniform float k, peak; uniform vec2 z; varying vec2 t;\n"
	ENLARGE
	"vec3 light(vec3 e) {\n"
	"	if (k == 1.0) {\n"
	"		vec3 p = pow(e, vec3(1.0 / 78.84375));\n"
	"		return 10000.0 / 203.0 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1.0 / 0.1593017578125));\n"
	"	}\n"
	"	if (k == 2.0) {\n"
	"		vec3 l = mix(e * e / 3.0, (exp((e - 0.55991073) / 0.17883277) + 0.28466892) / 12.0, step(0.5, e));\n"
	"		return 1000.0 / 203.0 * pow(dot(l, vec3(0.2627, 0.678, 0.0593)), 0.2) * l;\n"
	"	}\n"
	"	return pow(e, vec3(2.2));\n"
	"}\n"
	"#ifdef DOVI\n"
	"uniform vec4 bends[24], mixes[18]; uniform vec3 mixed;\n"
	"#define MIX(i) (mixes[i].x + dot(mixes[i].yzw, v) + dot(mixes[i + 1], w) + dot(mixes[i + 2].yzw, v * v) + dot(mixes[i + 3], w * w)"
	" + dot(mixes[i + 4].yzw, v * v * v) + dot(mixes[i + 5], w * w * w))\n"
	"vec3 bend(vec3 v) {\n"
	"	v = min(v * (1020.0 / 1023.0), 1.0);\n"
	"	vec4 w = vec4(v.xxy * v.yzz, v.x * v.y * v.z), y = bends[0], u = bends[8], c = bends[16];\n"
	"	for (int i = 1; i < 8; i++) {\n"
	"		if (v.x >= bends[i].x) y = bends[i];\n"
	"		if (v.y >= bends[8 + i].x) u = bends[8 + i];\n"
	"		if (v.z >= bends[16 + i].x) c = bends[16 + i];\n"
	"	}\n"
	"	vec3 bent = vec3(y.y, u.y, c.y) + v * (vec3(y.z, u.z, c.z) + v * vec3(y.w, u.w, c.w));\n"
	"	return clamp(mix(bent, vec3(MIX(0), MIX(6), MIX(12)), mixed), 0.0, 1.0);\n"
	"}\n"
	"#else\n"
	"#define bend(v) v\n"
	"#endif\n"
	"vec3 film() {\n"
	"	vec3 e = m * (bend(vec3(look(y, t, z).r, texture2D(c, t).ra)) - o);\n"
	"	if (k == 0.0)\n"
	"		return e;\n"
	"	vec3 l = max(g * light(clamp(e, 0.0, 1.0)), 0.0);\n"
	"	float x = max(max(l.r, l.g), l.b) / peak, s = (x - 0.6) / 0.4, h = max((1000.0 / 203.0 / peak - 0.6) / 0.4, 1.0);\n"
	"	if (k != 3.0 && s > 0.0)\n"
	"		l *= (0.6 + 0.4 * s * (1.0 + s / (h * h)) / (1.0 + s)) / x;\n"
	"	return pow(min(l, peak), vec3(1.0 / 2.2));\n"
	"}\n"
	"#ifdef HDR\n"
	"uniform sampler2D s; uniform vec2 zs; uniform float white; varying vec2 ts;\n"
	"const mat3 to_bt2020 = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956);\n"
	"void main() {\n"
	"	vec4 over = look(s, ts, zs).bgra;\n"
	"	vec2 away = abs(t - 0.5);\n"
	"	vec3 e = max(away.x, away.y) > 0.5 ? vec3(0.0) : max(film(), 0.0);\n"
	"	if (over.a > 0.0)\n"
	"		e = mix(e, pow(to_bt2020 * pow(min(over.rgb / over.a, 1.0), vec3(2.2)), vec3(1.0 / 2.2)), over.a);\n"
	"	vec3 p = pow(pow(e, vec3(2.2)) * white / 10000.0, vec3(0.1593017578125));\n"
	"	vec3 n = floor(1023.0 * pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375)) + 0.5);\n"
	"	gl_FragColor = vec4(mod(n.r, 256.0), floor(n.r / 256.0) + 4.0 * mod(n.g, 64.0),\n"
	"			    floor(n.g / 64.0) + 16.0 * mod(n.b, 16.0), floor(n.b / 16.0) + 192.0) / 255.0;\n"
	"}\n"
	"#else\n"
	"void main() { gl_FragColor = vec4(film(), 1.0); }\n"
	"#endif\n";

static struct video_shader {
	GLuint program;
	GLint place, turn, matrix, offset, kind, gamut, peak, enlarged, bends, mixes, mixed;
	GLint window_enlarged, white;
} video_shaders[2][2];   /* for Dolby Vision, for a screen with HDR: made when there is some */

static const struct video_shader *video_shader(int dovi, int hdr)
{
	struct video_shader *s = &video_shaders[dovi][hdr];
	char head[32];
	GLuint p = s->program;

	if (p)
		return s;
	snprintf(head, sizeof(head), "%s%s", dovi ? "#define DOVI\n" : "", hdr ? "#define HDR\n" : "");
	s->program = p = screen_link(head, video_vertex_source, video_fragment_source);
	s->place = glGetUniformLocation(p, "r");
	s->turn = glGetUniformLocation(p, "w");
	s->matrix = glGetUniformLocation(p, "m");
	s->offset = glGetUniformLocation(p, "o");
	s->kind = glGetUniformLocation(p, "k");
	s->gamut = glGetUniformLocation(p, "g");
	s->peak = glGetUniformLocation(p, "peak");
	s->enlarged = glGetUniformLocation(p, "z");
	s->bends = glGetUniformLocation(p, "bends");
	s->mixes = glGetUniformLocation(p, "mixes");
	s->mixed = glGetUniformLocation(p, "mixed");
	s->window_enlarged = glGetUniformLocation(p, "zs");
	s->white = glGetUniformLocation(p, "white");
	glUseProgram(p);
	glUniform1i(glGetUniformLocation(p, "y"), 0);
	glUniform1i(glGetUniformLocation(p, "c"), 1);
	glUniform1i(glGetUniformLocation(p, "s"), 2);
	return s;
}

#ifdef __SWITCH2__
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
 * Before each picture, once fill_window() knows how large it is: whether it
 * can be shown. The library takes a new size of the window only some pictures
 * later (it notices in a thread of its own), and what is drawn into the first
 * one of the new size is still as large as before: a corner of it all, or all
 * of it in a corner.
 */
static int picture_fits(void)
{
	static int patience;

	if (window_changed())
		patience = 30;
	if (!patience || (window_width == (EGLint)shown_width && window_height == (EGLint)shown_height))
		return 1;
	if (!--patience)
		host_log("gx: screen: pictures stay at %dx%d\n", window_width, window_height);
	return 0;
}
#else
static int window_is_new(void) { return 0; }
static int picture_fits(void) { return 1; }
#endif

/*
 * HDR (HDR10's PQ in BT.2020) while a film has it and the screen too. The
 * graphics library only makes RGBA8 images for the window. RGB10A2 has four
 * bytes as well, so the images are made as those (__wrap_gsvCreateImage()) and
 * the shader writes its bits. That takes new images, and nothing of ours has
 * done it before: should it end the program, the next start does without.
 */
static int screen_hdr;                 /* the window's images are for HDR */
static float hdr_peak, hdr_white;      /* the screen's, in nits; no HDR if hdr_peak is 0 */

#ifdef __SWITCH2__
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
	/* Without an image the library would give up the window for good. */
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

/* The library makes new images when the swap interval changes, and the old ones
 * stay on the screen until the first of them is shown. A new EGL surface would
 * get the old ones: they stay with the window while its context holds any. */
static void new_images(int hdr)
{
	__atomic_store_n(&hdr_wanted, hdr, __ATOMIC_RELAXED);
	glFinish();   /* images that the GPU still uses would never be freed */
	eglSwapInterval(screen_display, 0);
	eglSwapInterval(screen_display, 1);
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
#else
static void choose_light(const struct picture *video) { (void)video; }
#endif

/* The first picture after the start screen comes out of the dark that this
 * one went into, while the GPU was opened. */
#define APPEARS_NS 250000000ULL
static int appears;
static u64 dark_since;

int host_screen_changed(void)
{
	return screen_ready && (appears || window_is_new());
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

static int screen_open(void)
{
	static const char vertex_source[] =
		"attribute vec2 p; varying highp vec2 t;\n"
		"void main() { t = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); gl_Position = vec4(p, 0.0, 1.0); }\n";
	/* b is 1 for pixels that come blue first (a Wayland client's), o if what
	 * is behind them is to be seen. */
	static const char fragment_source[] =
		"precision highp float; uniform sampler2D s; uniform float b, o; uniform vec2 z; varying vec2 t;\n"
		ENLARGE
		"void main() { vec4 c = look(s, t, z); gl_FragColor = vec4(mix(c.rgb, c.bgr, b), mix(1.0, c.a, o)); }\n";
	static const GLfloat corners[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
	static const EGLint config_attribs[] = {
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE,
	};
	static const EGLint context_attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext context;
	EGLConfig config;
	EGLint count = 0;

	appears = console_on == SCREEN_START;
	console_off();
	dark_since = host_now_ns();

	screen_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (!eglInitialize(screen_display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API) ||
	    !eglChooseConfig(screen_display, config_attribs, &config, 1, &count) || count < 1) {
		host_log("gx: no EGL for the screen (%#x)\n", eglGetError());
		return -1;
	}
#ifdef __SWITCH2__
	if (trial_failed(LARGE_SCREEN))
		large_screen = NO_LARGE;
	size_window();
	window_changed();
#endif
	screen_surface = eglCreateWindowSurface(screen_display, config, nwindowGetDefault(), NULL);
	context = eglCreateContext(screen_display, config, EGL_NO_CONTEXT, context_attribs);
	if (screen_surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT ||
	    !eglMakeCurrent(screen_display, screen_surface, screen_surface, context)) {
		host_log("gx: no EGL surface for the screen (%#x)\n", eglGetError());
		return -1;
	}

	video_shader(0, 0);
	screen_program = screen_link("", vertex_source, fragment_source);
	glUseProgram(screen_program);
	screen_blue_first = glGetUniformLocation(screen_program, "b");
	screen_see_through = glGetUniformLocation(screen_program, "o");
	screen_enlarged = glGetUniformLocation(screen_program, "z");
	glGenTextures(3, screen_textures);
	for (int i = 0; i < 3; i++) {
		glBindTexture(GL_TEXTURE_2D, screen_textures[i]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
	glEnableVertexAttribArray(0);
	return 0;
}

/* All of the window, whatever its size: the library has the new one with the
 * first command of a picture. */
static void fill_window(void)
{
	static EGLint was_width, was_height;

	eglQuerySurface(screen_display, screen_surface, EGL_WIDTH, &window_width);
	eglQuerySurface(screen_display, screen_surface, EGL_HEIGHT, &window_height);
	if (window_width == was_width && window_height == was_height)
		return;
	glViewport(0, 0, window_width, window_height);
	host_log("gx: screen: pictures of %dx%d\n", window_width, window_height);
	was_width = window_width;
	was_height = window_height;
}

/* For a texture of this size on so many of the window's dots across. */
static void set_enlarged(GLint uniform, int width, int height, float across)
{
	int enlarged = across > width;

	glUniform2f(uniform, enlarged ? width : 0, enlarged ? height : 0);
}

/* Draws a picture of a video where it belongs; with HDR all of the screen, the
 * window too, whose texture has this size. */
static void draw_video(const struct picture *v, int window_texture_width, int window_texture_height)
{
	static unsigned drawn;
	int fresh = v->serial != drawn;
	const struct gx_colours *c = &v->colours;
	const struct dovi *dovi = v->has_dovi ? &v->dovi : NULL;
	const struct video_shader *to = video_shader(v->has_dovi, screen_hdr);
	int bt2020 = c->space == GX_BT2020 || c->space == GX_BT2020_CL;
	int wide = c->primaries == GX_BT2020;
	float kr = bt2020 ? 0.2627f : c->space == GX_BT709 ? 0.2126f : 0.299f;
	float kb = bt2020 ? 0.0593f : c->space == GX_BT709 ? 0.0722f : 0.114f;
	float kg = 1 - kr - kb;
	float ys = c->full_range ? 1 : 255 / 219.0f, cs = c->full_range ? 1 : 255 / 224.0f;
	/* A column each for Y, U and V. */
	const GLfloat matrix[9] = {
		ys, ys, ys,
		0, -2 * kb * (1 - kb) / kg * cs, 2 * (1 - kb) * cs,
		2 * (1 - kr) * cs, -2 * kr * (1 - kr) / kg * cs, 0,
	};
	/* BT.2020's red, green and blue in BT.709's, and the other way. The
	 * screen's are BT.2020's with HDR, else BT.709's. */
	static const GLfloat same[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	static const GLfloat to_bt709[9] = {
		1.6605f, -0.1246f, -0.0182f, -0.5876f, 1.1329f, -0.1006f, -0.0728f, -0.0083f, 1.1187f,
	};
	static const GLfloat to_bt2020[9] = {
		0.6274f, 0.0691f, 0.0164f, 0.3293f, 0.9195f, 0.0880f, 0.0433f, 0.0114f, 0.8956f,
	};
	const GLfloat *from_bt2020 = screen_hdr ? same : to_bt709, *from_bt709 = screen_hdr ? to_bt2020 : same;

	/* Of the angle that it is turned by, and how much of the window its rows take. */
	GLfloat cosine = (1 - v->turned) % 2, sine = (2 - v->turned) % 2;
	float across = v->turned % 2 ? (float)(v->bottom - v->top) * window_height / WL_SCREEN_HEIGHT :
				       (float)(v->right - v->left) * window_width / WL_SCREEN_WIDTH;

	drawn = v->serial;
	glUseProgram(to->program);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, screen_textures[2]);
	if (fresh)
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, v->width / 2, v->height / 2, 0,
			     GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, v->y + (size_t)v->width * v->height);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, screen_textures[1]);
	if (fresh)
		glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, v->width, v->height, 0,
			     GL_LUMINANCE, GL_UNSIGNED_BYTE, v->y);
	glUniform4f(to->place, v->left * 2.0f / WL_SCREEN_WIDTH - 1, 1 - v->bottom * 2.0f / WL_SCREEN_HEIGHT,
		    v->right * 2.0f / WL_SCREEN_WIDTH - 1, 1 - v->top * 2.0f / WL_SCREEN_HEIGHT);
	glUniformMatrix2fv(to->turn, 1, GL_FALSE, (GLfloat[]){ cosine, -sine, sine, cosine });
	if (dovi) {
		GLfloat gamut[9] = { 0 };

		for (int i = 0; i < 9; i++) {
			for (int k = 0; k < 3; k++)
				gamut[i] += from_bt2020[3 * k + i % 3] * dovi->to_bt2020[i / 3 * 3 + k];
		}
		glUniformMatrix3fv(to->matrix, 1, GL_FALSE, dovi->to_eye);
		glUniform3fv(to->offset, 1, dovi->offset);
		glUniform1f(to->kind, 1);
		glUniformMatrix3fv(to->gamut, 1, GL_FALSE, gamut);
		glUniform4fv(to->bends, 24, dovi->bends[0][0]);
		glUniform4fv(to->mixes, 18, dovi->mixes[0][0]);
		glUniform3fv(to->mixed, 1, dovi->mixed);
	} else {
		glUniformMatrix3fv(to->matrix, 1, GL_FALSE, matrix);
		glUniform3f(to->offset, c->full_range ? 0 : 16 / 255.0f, 128 / 255.0f, 128 / 255.0f);
		glUniform1f(to->kind, c->transfer == GX_PQ ? 1 : c->transfer == GX_HLG ? 2 : wide ? 3 : 0);
		glUniformMatrix3fv(to->gamut, 1, GL_FALSE, wide ? from_bt2020 : from_bt709);
	}
	glUniform1f(to->peak, screen_hdr ? hdr_peak / hdr_white : 1);
	set_enlarged(to->enlarged, v->width, v->height, across);
	if (screen_hdr) {
		glUniform1f(to->white, hdr_white);
		set_enlarged(to->window_enlarged, window_texture_width, window_texture_height, window_width);
		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, screen_textures[0]);
		glActiveTexture(GL_TEXTURE0);
	}
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glUseProgram(screen_program);
	glBindTexture(GL_TEXTURE_2D, screen_textures[0]);
}

/* Shows pixels of four bytes, red first or blue first (NULL: those of last
 * time), over a video if there is one; twice when the picture is to stay
 * (there are two buffers, and the screen shows either), and not yet if passes
 * is 0. Of a picture as large
 * as the last only the rows from top to before bottom are taken. The time that
 * took, in nanoseconds. */
static u64 screen_show(const u8 *pixels, int width, int height, int top, int bottom, int blue_first, int passes,
		       const struct picture *video)
{
	static int texture_width, texture_height;
	u64 copying = 0;

	if (!screen_ready) {
		int failed;

		opening_screen = threadGetCurHandle();
		failed = screen_open();
		opening_screen = 0;
		if (failed)
			return 0;
		screen_ready = 1;
		update_watch();
	}
	if (passes > 0)   /* else the film comes with the next picture */
		choose_light(video);
	glUseProgram(screen_program);
	glBindTexture(GL_TEXTURE_2D, screen_textures[0]);
	glUniform1f(screen_blue_first, blue_first ? 1.0f : 0.0f);
	glUniform1f(screen_see_through, video ? 1.0f : 0.0f);
	if (pixels) {
		u64 start = host_now_ns();

		if (width != texture_width || height != texture_height || bottom - top == height)
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		else
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, top, width, bottom - top, GL_RGBA, GL_UNSIGNED_BYTE,
					pixels + (size_t)top * width * 4);
		texture_width = width;
		texture_height = height;
		copying = host_now_ns() - start;
	}
	while (passes > 0) {
		float light;

		glClearColor(0, 0, 0, screen_hdr ? 192 / 255.0f : 1);   /* with HDR blue has the other bits */
		glClear(GL_COLOR_BUFFER_BIT);
		fill_window();
		if (!picture_fits()) {
			eglSwapBuffers(screen_display, screen_surface);
			continue;
		}
		if (video)
			draw_video(video, texture_width, texture_height);
		if (screen_hdr) {
			eglSwapBuffers(screen_display, screen_surface);
			passes--;
			continue;
		}
		if (video) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		} else if ((light = light_now()) < 1) {
			glEnable(GL_BLEND);
			glBlendColor(0, 0, 0, light);
			glBlendFunc(GL_CONSTANT_ALPHA, GL_ZERO);
		}
		set_enlarged(screen_enlarged, texture_width, texture_height, window_width);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		glDisable(GL_BLEND);
		eglSwapBuffers(screen_display, screen_surface);
		passes--;
	}
	return copying;
}

/* Puts a PNG on the screen in place of the console: the page a headless
 * Chromium drew when it was asked for a picture. The text that follows only
 * goes to the log. */
static void show_picture(const char *path)
{
	png_image image = { .version = PNG_IMAGE_VERSION };
	u8 *pixels;

	if (!png_image_begin_read_from_file(&image, path))
		return;
	image.format = PNG_FORMAT_RGBA;
	pixels = malloc(PNG_IMAGE_SIZE(image));
	if (!pixels || !png_image_finish_read(&image, NULL, pixels, 0, NULL)) {
		png_image_free(&image);
		free(pixels);
		return;
	}
	host_log("gx: showing %s (%ux%u); the rest is in the log\n", path, image.width, image.height);
	sync_log();
	screen_show(pixels, image.width, image.height, 0, image.height, 0, 2, NULL);
	host_log("gx: shown (GL error %#x)\n", glGetError());
	free(pixels);
}

/* ---------- a screen and a user for Chromium (cdp.c) ---------- */

/* Writes a number in the top left corner of a picture: the pictures per
 * second, while smoothness is what is being worked on. */
static void draw_number(u8 *pixels, int width, int height, int number)
{
	/* Digits of 3 by 5 dots, a row per three bits, top row first. */
	static const u16 digits[10] = {
		075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717,
	};
	enum { DOT = 6, GAP = 3 };
	char text[8];
	int count = snprintf(text, sizeof(text), "%d", number < 0 ? 0 : number > 999 ? 999 : number);
	int box_w = count * (3 * DOT + GAP) + GAP, box_h = 5 * DOT + 2 * GAP;

	if (box_w > width || box_h > height)
		return;
	for (int y = 0; y < box_h; y++)
		memset(pixels + (size_t)y * width * 4, 0, box_w * 4);
	for (int i = 0; i < count; i++) {
		u16 shape = digits[text[i] - '0'];

		for (int dot = 0; dot < 15; dot++) {
			int x0 = GAP + i * (3 * DOT + GAP) + dot % 3 * DOT, y0 = GAP + dot / 3 * DOT;

			if (!(shape >> (14 - dot) & 1))
				continue;
			for (int y = y0; y < y0 + DOT; y++)
				for (int x = x0; x < x0 + DOT; x++)
					memcpy(pixels + ((size_t)y * width + x) * 4, "\x30\xff\x30\xff", 4);
		}
	}
}

void host_frame(const uint8_t *jpeg, size_t len)
{
	static tjhandle decoder;
	static u8 *pixels;
	static int room, frames;
	int width = 0, height = 0, subsampling = 0, colorspace = 0;

	if (!decoder)
		decoder = tjInitDecompress();
	if (!decoder || tjDecompressHeader3(decoder, jpeg, len, &width, &height, &subsampling,
					    &colorspace) || width <= 0 || height <= 0)
		return;
	if (width * height * 4 > room) {
		free(pixels);
		room = width * height * 4;
		pixels = malloc(room);
	}
	if (!pixels || tjDecompress2(decoder, jpeg, len, pixels, width, 0, height, TJPF_RGBA,
				     TJFLAG_FASTDCT))
		return;
	if (!frames++)
		host_log("gx: first picture of the page (%dx%d); the rest is in the log\n", width, height);
	draw_number(pixels, width, height, cdp_frames_per_second);
	screen_show(pixels, width, height, 0, height, 0, 1, NULL);
}

/* Whether a picture has one colour only. */
static int is_empty(const uint8_t *pixels, int width, int height, int stride)
{
	for (int y = 0; y < height; y++, pixels += stride)
		if (memcmp(pixels, pixels + 4, (width - 1) * 4) || (y && memcmp(pixels, pixels - stride, 4)))
			return 0;
	return 1;
}

/* The window of a Chromium that has one (wl.c): its pixels as they are. */
uint64_t host_present(const uint8_t *pixels, int width, int height, int stride, int top, int bottom,
		      const struct picture *video, int now)
{
	static u8 *packed;
	static int room;

	/* The screen is the guest's own once it draws with the GPU. */
	if (window_surface != EGL_NO_SURFACE)
		return 0;
	/* The start screen stays until there is something to see. */
	if (console_on == SCREEN_START && (!pixels || is_empty(pixels, width, height, stride)))
		return 0;
	if (pixels && stride != width * 4) {
		/* GLES 2 takes rows that follow each other. */
		if (width * height * 4 > room) {
			free(packed);
			room = width * height * 4;
			packed = malloc(room);
		}
		if (!packed)
			return 0;
		for (int y = 0; y < height; y++)
			memcpy(packed + (size_t)y * width * 4, pixels + (size_t)y * stride, width * 4);
		pixels = packed;
	}
	return screen_show(pixels, width, height, top, bottom, 1, now ? 1 : 0, video);
}

#ifdef __SWITCH2__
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
	static Thread thread;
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
			Result made = threadCreate(&thread, watch_screen, NULL, NULL, 0x8000, 0x2B, -2);

			if (R_SUCCEEDED(made)) {
				svcSetThreadCoreMask(thread.handle, -3, cores);
				know_thread(thread.handle, "screen");
				made = threadStart(&thread);
			}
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
#endif

/*
 * The user: a finger on the screen is a finger on the page; the sticks
 * scroll; R is the Enter key and L the Backspace key. With the Chromium that
 * has a window (wl.c), the d-pad moves the focus about the page, A chooses
 * what has it (text gets the keyboard) and Y brings up the keyboard on the
 * address. With the headless one
 * (cdp.c), the d-pad scrolls too, A asks for text to type, B goes back, X
 * reloads and Y asks for an address. (+ quits, in main().)
 */
static int ask_text(const char *guide, const char *initial, char *out, size_t room)
{
	SwkbdConfig keyboard;
	Result rc = swkbdCreate(&keyboard, 0);

	out[0] = 0;
	if (R_FAILED(rc))
		return 0;
	swkbdConfigMakePresetDefault(&keyboard);
	swkbdConfigSetGuideText(&keyboard, guide);
	swkbdConfigSetInitialText(&keyboard, initial);
	rc = swkbdShow(&keyboard, out, room);
	swkbdClose(&keyboard);
	return R_SUCCEEDED(rc) && out[0];
}

/* -T: YouTube's TV page. It sends other browsers to the desktop site, so the
 * browser says it is the Switch's own; it fills the screen, and the pad is a
 * remote control (tv_buttons()). */
static int tv_mode;
static int start_full_screen;   /* -F */
static int stay_720p;           /* -l */

/* 1920 x 1080 in the dock, 1280 x 720 out of it (wl.h); said to wl.c when
 * it changes. On the Switch 2, whose own screen is 1920 x 1080, that in both:
 * pages are laid out the same, and drawn as sharp as each screen is. */
static u64 screen_changed;   /* when tv_screen() last changed it */

#ifdef __SWITCH2__
#define HANDHELD_WIDTH 1920
#define HANDHELD_HEIGHT 1080
#else
#define HANDHELD_WIDTH 1280
#define HANDHELD_HEIGHT 720
#endif

static void tv_screen(void)
{
	static int was = -1;
	int docked = appletGetOperationMode() == AppletOperationMode_Console;
	int width = docked ? 1920 : HANDHELD_WIDTH, height = docked ? 1080 : HANDHELD_HEIGHT;

	if (docked == was)
		return;
	if (was >= 0)
		screen_changed = armGetSystemTick();
	was = docked;
	wl_set_screen(width, height);
	host_log("gx: %s: %d x %d\n", docked ? "on a TV" : "handheld", width, height);
}
#define TV_USER_AGENT "Mozilla/5.0 (Nintendo Switch; WebApplet) AppleWebKit/609.4 (KHTML, like Gecko) " \
	"NF/6.0.2.20.5 NintendoBrowser/5.1.0.22023 Dalvik/2.1.0 (Linux; U; Android 5.1.1; AEOBC Build/LVY48f)"

int host_ask_text(char *text, size_t room)
{
	char initial[512];

	snprintf(initial, sizeof(initial), "%s", text);
	return ask_text("Text", initial, text, room);
}

/* What host_input() still has to give, when one look at the pad makes more
 * than one thing. */
#define QUEUED 64
static struct cdp_input queued[QUEUED];
static int queue_head, queue_count;
static int to_launcher;   /* and the launcher after (the overlay's Launcher) */

static void push(int type, int x, int y)
{
	struct cdp_input *q;

	if (queue_count == QUEUED)
		return;
	q = &queued[(queue_head + queue_count++) % QUEUED];
	q->type = type;
	q->x = x;
	q->y = y;
	q->finger = 0;
	q->text[0] = 0;
}

static void push_touch(int type, int finger, int x, int y)
{
	push(type, x, y);
	if (queue_count)
		queued[(queue_head + queue_count - 1) % QUEUED].finger = finger;
}

/* Keyboard and mouse mode (chosen in the overlay): the pad is a keyboard and
 * a mouse, for games made for them. What each input gives (keys.h) is the
 * launcher's to change: -K<key>,<key>,... in the order of keys.h. */
static const u64 game_buttons[GX_INPUTS] = {
	HidNpadButton_StickLUp, HidNpadButton_StickLDown, HidNpadButton_StickLLeft, HidNpadButton_StickLRight,
	HidNpadButton_A, HidNpadButton_B, HidNpadButton_X, HidNpadButton_Y,
	HidNpadButton_L, HidNpadButton_R, HidNpadButton_ZL, HidNpadButton_ZR,
	HidNpadButton_Up, HidNpadButton_Down, HidNpadButton_Left, HidNpadButton_Right,
	HidNpadButton_Minus, HidNpadButton_StickL, HidNpadButton_StickR,
};
static int game_bindings[GX_INPUTS];
static u64 game_held;

static void game_bindings_parse(const char *list)
{
	for (int i = 0; i < GX_INPUTS; i++)
		game_bindings[i] = gx_inputs[i].default_key;
	for (int i = 0; list && *list && i < GX_INPUTS; i++) {
		char *end;
		long key = strtol(list, &end, 0);

		if (end == list)
			break;
		game_bindings[i] = (int)key;
		list = *end == ',' ? end + 1 : end;
	}
}

static void game_key(int key, int down)
{
	if (!key)
		return;
	if (key == GX_WHEEL_UP || key == GX_WHEEL_DOWN) {
		/* A notch of the wheel for each press. */
		if (down)
			push(CDP_SCROLL, 0, key == GX_WHEEL_UP ? -53 : 53);
	} else if (key >= 0x110) {
		push(CDP_BUTTON, key, down);
	} else {
		push(down ? CDP_KEY_DOWN : CDP_KEY_UP, key, 0);
	}
}

/*
 * A keyboard on the console (USB, or one a tool says is there): its keys go
 * to the window as they are, by their Linux numbers, the modifiers with them
 * (wl.c tells the client which are held). HID usage to Linux key: the table
 * of Linux's hid-input.c, up to the keypad, then the modifiers.
 */
static const unsigned char hid_keys[0x70] = {
	  0,  0,  0,  0, 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38,
	 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44,  2,  3,
	  4,  5,  6,  7,  8,  9, 10, 11, 28,  1, 14, 15, 57, 12, 13, 26,
	 27, 43, 43, 39, 40, 41, 51, 52, 53, 58, 59, 60, 61, 62, 63, 64,
	 65, 66, 67, 68, 87, 88, 99, 70,119,110,102,104,111,107,109,106,
	105,108,103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71,
	 72, 73, 82, 83, 86,127,116,117,183,184,185,186,187,188,189,190,
};
static const unsigned char hid_modifier_keys[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };

static void keyboard_poll(void)
{
	static u64 was[4];
	static int ready;
	HidKeyboardState state;
	u64 keys[4];

	if (!ready) {
		hidInitializeKeyboard();
		ready = 1;
	}
	if (!hidGetKeyboardStates(&state, 1))
		return;
	memcpy(keys, state.keys, sizeof(keys));
	/* The modifiers held, also when only said apart from the keys. */
	if (state.modifiers & HidKeyboardModifier_Control)
		keys[3] |= 1ULL << (0xe0 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_Shift)
		keys[3] |= 1ULL << (0xe1 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_LeftAlt)
		keys[3] |= 1ULL << (0xe2 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_Gui)
		keys[3] |= 1ULL << (0xe3 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_RightAlt)
		keys[3] |= 1ULL << (0xe6 - 0xc0);
	/* Modifiers down first and up last, so that they are held around the
	 * keys that came with them. */
	for (int pass = 0; pass < 3; pass++)
		for (int usage = 4; usage < 256; usage++) {
			int modifier = usage >= 0xe0 && usage <= 0xe7;
			int now = (int)(keys[usage / 64] >> (usage % 64)) & 1;
			int before = (int)(was[usage / 64] >> (usage % 64)) & 1;
			int key = modifier ? hid_modifier_keys[usage - 0xe0] : usage < 0x70 ? hid_keys[usage] : 0;
			/* 0: modifiers down, 1: the other keys, 2: modifiers up */
			int its_pass = !modifier ? 1 : now ? 0 : 2;

			if (now == before || !key || pass != its_pass)
				continue;
			push(now ? CDP_KEY_DOWN : CDP_KEY_UP, key, 0);
		}
	memcpy(was, keys, sizeof(was));
}

/* Everything held is let go: when the overlay opens, or the mode changes. */
static void game_release(void)
{
	for (int i = 0; i < GX_INPUTS; i++)
		if (game_held & game_buttons[i])
			game_key(game_bindings[i], 0);
	game_held = 0;
}

static void game_input(PadState *pad)
{
	static u64 last;
	static float carry_x, carry_y;
	u64 held = padGetButtons(pad), now = armGetSystemTick();
	HidAnalogStickState stick = padGetStickPos(pad, 1);
	float seconds = armTicksToNs(now - last) / 1e9f, v[2] = { stick.x / 32767.0f, -stick.y / 32767.0f };

	for (int i = 0; i < GX_INPUTS; i++)
		if ((held ^ game_held) & game_buttons[i])
			game_key(game_bindings[i], !!(held & game_buttons[i]));
	game_held = held;
	/* The right stick moves the mouse: slowly near the middle, up to 1000
	 * pixels a second, however often the pad is looked at. */
	last = now;
	if (seconds > 0.05f)
		seconds = 0.05f;
	for (int i = 0; i < 2; i++) {
		float a = fabsf(v[i]);

		a = a < 0.12f ? 0 : (a - 0.12f) / 0.88f;
		v[i] = copysignf(a * a * 1000.0f * seconds, v[i]);
	}
	carry_x += v[0];
	carry_y += v[1];
	if ((int)carry_x || (int)carry_y) {
		push(CDP_MOTION, (int)carry_x, (int)carry_y);
		carry_x -= (int)carry_x;
		carry_y -= (int)carry_y;
	}
}

/*
 * Controller mode (chosen in the overlay): pages see the pad as a game
 * controller, through the Gamepad API. Chromium finds controllers the way it
 * does on any Linux: devices of the input subsystem in sysfs that udev has
 * marked as joysticks, read through joydev (/dev/input/js*). So the kernel
 * is given one (uinput) when it starts, before Chromium looks, and what udev
 * would have written about it is written here (there is no udev). It says it
 * is an Xbox 360 pad, with the buttons and axes of Linux's driver for one, so
 * that Chromium maps it as a standard controller. The buttons go by where they
 * are: the Switch's B is the Xbox's A.
 */
#define UI_DEV_CREATE 0x5501
#define UI_DEV_SETUP 0x405c5503
#define UI_ABS_SETUP 0x401c5504
#define UI_SET_EVBIT 0x40045564
#define UI_SET_KEYBIT 0x40045565
#define UI_SET_ABSBIT 0x40045567
#define EV_SYN 0
#define EV_KEY 1
#define EV_ABS 3

static int gamepad_fd = -1;

/* Linux's buttons of an Xbox 360 pad, in the order joydev numbers them, and
 * the Switch buttons that press them (0: none, the Xbox button). */
static const struct {
	int code;
	u64 button;
} gamepad_buttons[] = {
	{ 0x130, HidNpadButton_B },       /* BTN_A */
	{ 0x131, HidNpadButton_A },       /* BTN_B */
	{ 0x133, HidNpadButton_Y },       /* BTN_X */
	{ 0x134, HidNpadButton_X },       /* BTN_Y */
	{ 0x136, HidNpadButton_L },       /* BTN_TL */
	{ 0x137, HidNpadButton_R },       /* BTN_TR */
	{ 0x13a, HidNpadButton_Minus },   /* BTN_SELECT */
	{ 0x13b, 0 },                     /* BTN_START: + let go quickly, see gamepad_input() */
	{ 0x13c, 0 },                     /* BTN_MODE */
	{ 0x13d, HidNpadButton_StickL },  /* BTN_THUMBL */
	{ 0x13e, HidNpadButton_StickR },  /* BTN_THUMBR */
};
/* Its axes: the sticks, the triggers (0 to 255), the d-pad (-1 to 1). */
enum { AX_X, AX_Y, AX_Z, AX_RX, AX_RY, AX_RZ, AX_HAT_X, AX_HAT_Y, AXES };
static const int gamepad_axis_codes[AXES] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x10, 0x11 };
static int gamepad_state[sizeof(gamepad_buttons) / sizeof(gamepad_buttons[0]) + AXES];

static void read_small_file(const char *path, char *out, size_t room)
{
	int fd = lkl_sys_open(path, LKL_O_RDONLY, 0);
	long n = fd >= 0 ? lkl_sys_read(fd, out, room - 1) : 0;

	out[n > 0 ? n : 0] = 0;
	if (fd >= 0)
		lkl_sys_close(fd);
}

static void write_small_file(const char *path, const char *text)
{
	int fd = lkl_sys_open(path, LKL_O_WRONLY | LKL_O_CREAT | LKL_O_TRUNC, 0644);

	if (fd >= 0) {
		lkl_sys_write(fd, text, strlen(text));
		lkl_sys_close(fd);
	}
}

static void gamepad_create(void)
{
	struct {
		uint16_t bustype, vendor, product, version;
		char name[80];
		uint32_t ff_effects_max;
	} setup = { 0x03, 0x045e, 0x028e, 0x0114, "Microsoft X-Box 360 pad", 0 };
	struct {
		uint16_t code, pad;
		int32_t value, minimum, maximum, fuzz, flat, resolution;
	} axis;
	char path[64], dev[32];
	int fd;

	lkl_sys_mknod("/dev/uinput", LKL_S_IFCHR | 0600, 10 << 8 | 223);
	fd = lkl_sys_open("/dev/uinput", LKL_O_WRONLY | LKL_O_NONBLOCK, 0);
	if (fd < 0) {
		host_log("gx: no controller for pages: no uinput (%d)\n", fd);
		return;
	}
	lkl_sys_ioctl(fd, UI_SET_EVBIT, EV_KEY);
	for (size_t i = 0; i < sizeof(gamepad_buttons) / sizeof(gamepad_buttons[0]); i++)
		lkl_sys_ioctl(fd, UI_SET_KEYBIT, gamepad_buttons[i].code);
	lkl_sys_ioctl(fd, UI_SET_EVBIT, EV_ABS);
	for (int i = 0; i < AXES; i++) {
		memset(&axis, 0, sizeof(axis));
		axis.code = gamepad_axis_codes[i];
		axis.minimum = i == AX_Z || i == AX_RZ ? 0 : i >= AX_HAT_X ? -1 : -32768;
		axis.maximum = i == AX_Z || i == AX_RZ ? 255 : i >= AX_HAT_X ? 1 : 32767;
		lkl_sys_ioctl(fd, UI_SET_ABSBIT, axis.code);
		lkl_sys_ioctl(fd, UI_ABS_SETUP, (long)&axis);
	}
	if (lkl_sys_ioctl(fd, UI_DEV_SETUP, (long)&setup) < 0 || lkl_sys_ioctl(fd, UI_DEV_CREATE, 0) < 0) {
		host_log("gx: no controller for pages: uinput said no\n");
		lkl_sys_close(fd);
		return;
	}
	gamepad_fd = fd;
	/* Its nodes in /dev, and udev's word that they are a joystick. */
	lkl_sys_mkdir("/dev/input", 0755);
	lkl_sys_mkdir("/run/udev", 0755);
	lkl_sys_mkdir("/run/udev/data", 0755);
	for (int kind = 0; kind < 2; kind++)
		for (int n = 0; n < 8; n++) {
			unsigned major, minor;

			snprintf(path, sizeof(path), "/sys/class/input/%s%d/dev", kind ? "event" : "js", n);
			read_small_file(path, dev, sizeof(dev));
			if (sscanf(dev, "%u:%u", &major, &minor) != 2)
				continue;
			snprintf(path, sizeof(path), "/dev/input/%s%d", kind ? "event" : "js", n);
			lkl_sys_mknod(path, LKL_S_IFCHR | 0666, major << 8 | minor);
			snprintf(path, sizeof(path), "/run/udev/data/c%u:%u", major, minor);
			write_small_file(path, "I:1000000\nE:ID_INPUT=1\nE:ID_INPUT_JOYSTICK=1\n"
					       "E:ID_BUS=usb\nE:ID_VENDOR_ID=045e\nE:ID_MODEL_ID=028e\n");
			host_log("gx: a controller for pages: /dev/input/%s%d (%u:%u)\n", kind ? "event" : "js", n,
				 major, minor);
		}
}

static void gamepad_send(int type, int code, int value)
{
	struct {
		int64_t seconds, microseconds;
		uint16_t type, code;
		int32_t value;
	} event = { 0, 0, (uint16_t)type, (uint16_t)code, value };

	lkl_sys_write(gamepad_fd, (const char *)&event, sizeof(event));
}

/* The pad as it is now (neutral: nothing pressed), to Chromium. + pressed
 * and let go within half a second is Start, held longer the overlay. */
static u64 gamepad_start_until;   /* Start is pressed until then (gamepad_plus()) */

static void gamepad_input(PadState *pad, int neutral)
{
	const int buttons = sizeof(gamepad_buttons) / sizeof(gamepad_buttons[0]);
	u64 held = neutral ? 0 : padGetButtons(pad), now = armGetSystemTick();
	HidAnalogStickState left = neutral ? (HidAnalogStickState){ 0 } : padGetStickPos(pad, 0);
	HidAnalogStickState right = neutral ? (HidAnalogStickState){ 0 } : padGetStickPos(pad, 1);
	int state[sizeof(gamepad_state) / sizeof(gamepad_state[0])], changed = 0;

	if (gamepad_fd < 0)
		return;
	for (int i = 0; i < buttons; i++)
		state[i] = gamepad_buttons[i].button && (held & gamepad_buttons[i].button);
	state[7] = !neutral && gamepad_start_until && now < gamepad_start_until;   /* Start */
	if (!state[7])
		gamepad_start_until = 0;
	state[buttons + AX_X] = left.x;
	state[buttons + AX_Y] = -left.y;
	state[buttons + AX_RX] = right.x;
	state[buttons + AX_RY] = -right.y;
	state[buttons + AX_Z] = held & HidNpadButton_ZL ? 255 : 0;
	state[buttons + AX_RZ] = held & HidNpadButton_ZR ? 255 : 0;
	state[buttons + AX_HAT_X] = (held & HidNpadButton_Right ? 1 : 0) - (held & HidNpadButton_Left ? 1 : 0);
	state[buttons + AX_HAT_Y] = (held & HidNpadButton_Down ? 1 : 0) - (held & HidNpadButton_Up ? 1 : 0);
	for (int i = 0; i < buttons + AXES; i++) {
		if (state[i] == gamepad_state[i])
			continue;
		if (i < buttons)
			gamepad_send(EV_KEY, gamepad_buttons[i].code, state[i]);
		else
			gamepad_send(EV_ABS, gamepad_axis_codes[i - buttons], state[i]);
		gamepad_state[i] = state[i];
		changed = 1;
	}
	if (changed)
		gamepad_send(EV_SYN, 0, 0);
}

/* + in controller mode: 1 when it has been held long enough to open the
 * overlay; let go sooner, it presses Start for a tenth of a second. */
static int gamepad_plus(PadState *pad, u64 down)
{
	static u64 since;
	static int used;
	u64 now = armGetSystemTick();

	if (padGetButtons(pad) & HidNpadButton_Plus) {
		/* Only a press seen from its start: not the + that closed the
		 * overlay, still held. */
		if (!since && !(down & HidNpadButton_Plus))
			return 0;
		if (!since) {
			since = now;
			used = 0;
		}
		if (!used && armTicksToNs(now - since) > 500000000ULL) {
			used = 1;
			return 1;
		}
		return 0;
	}
	if (since && !used)
		gamepad_start_until = now + armNsToTicks(100000000ULL);
	since = 0;
	return 0;
}

/* What was chosen in the overlay; it closes. */
static int overlay_chose(int what, struct cdp_input *in)
{
	if (what == OVERLAY_NONE)
		return 0;
	overlay_close();
	switch (what) {
	case OVERLAY_FULL_SCREEN:
		in->type = CDP_KEY;
		in->x = 87;   /* F11 */
		return 1;
	case OVERLAY_ORIENTATION:
		wl_set_portrait(!wl_portrait());
		return 0;
	case OVERLAY_COPY:
	case OVERLAY_PASTE:
		in->type = CDP_CONTROL_KEY;
		in->x = what == OVERLAY_COPY ? 46 /* C */ : 47 /* V */;
		return 1;
	case OVERLAY_PICKED: {
		/* The card is /root/SD in the guest (mount_home()). */
		char path[1100];

		snprintf(path, sizeof(path), "/root/SD/%s", overlay_picked() + strlen("sdmc:/"));
		cdp_file_chosen(path);
		return 0;
	}
	case OVERLAY_KEYBOARD:
		if (ask_text("Text to type", "", in->text, sizeof(in->text))) {
			in->type = CDP_TEXT;
			return 1;
		}
		return 0;
	case OVERLAY_LAUNCHER:
		to_launcher = 1;
		/* fall through */
	case OVERLAY_QUIT:
		__atomic_store_n(&quit_wanted, 1, __ATOMIC_SEQ_CST);
		return 0;
	}
	return 0;
}

/* The browser's controls (overlay mode Browser): the left stick moves a
 * mouse pointer, which A clicks with while it is shown; the right stick
 * scrolls, both ways. The pointer is drawn over the screen by glwin.c
 * (gl_cursor()); it goes when a finger or the d-pad is used. */
static int cursor_shown, a_is_click, zr_is_click;
static u64 cursor_moved;   /* when it last moved or went: the page is drawn meanwhile */

static void cursor_hide(u64 now)
{
	if (cursor_shown) {
		cursor_shown = 0;
		cursor_moved = now;
	}
}

#ifdef __SWITCH2__
/*
 * The Joy-Con 2 as a mouse (libounce's PadPointer): slid on a table, its
 * sensor moves the pointer, its L/ZL or R/ZR click (left, and right or
 * middle if the system says so) and its stick is the wheel. The system
 * reports a Joy-Con as a pointer even in the hand, so the mouse is in use
 * once it has really moved (MOUSE_START units), and until it has done
 * nothing for MOUSE_IDLE_NS; meanwhile L, R, ZL and ZR are its buttons and
 * not the browser's keys. Positions are in the window's units (wl.h).
 */
#define MOUSE_START 6
#define MOUSE_IDLE_NS 3000000000ULL

static PadPointer joycon;
static int joycon_state;      /* 0 not yet, 1 ready, -1 none */
static u64 joycon_last;       /* when it last moved or clicked, in use */
static u32 joycon_held;       /* the buttons the page was told are down */

static int joycon_mouse(PadState *pad, u64 now)
{
	static int travel;
	static u64 travel_since;
	static int said;
	static const struct { u32 bit; int code; } buttons[] = {
		{ HidMouseButton_Left, 0x110 }, { HidMouseButton_Right, 0x111 }, { HidMouseButton_Middle, 0x112 },
	};
	int moved, in_use;

	if (!joycon_state) {
		Result rc = padPointerInitialize(&joycon, wl_width, wl_height);

		joycon_state = R_SUCCEEDED(rc) ? 1 : -1;
		host_log("gx: Joy-Con mouse: %s (%#x)\n", joycon_state > 0 ? "ready" : "none", rc);
	}
	if (joycon_state < 0)
		return 0;
	padPointerUpdate(&joycon, pad);
	if (!joycon.active)
		return 0;
	moved = abs(joycon.delta_x) + abs(joycon.delta_y);
	in_use = joycon_last && armTicksToNs(now - joycon_last) < MOUSE_IDLE_NS;
	if (!in_use && moved) {
		/* Out of use: enough of a slide, and not a tremble in the hand. */
		if (armTicksToNs(now - travel_since) > 300000000ULL)
			travel = 0;
		if (!travel)
			travel_since = now;
		travel += moved;
		if (travel >= MOUSE_START) {
			in_use = 1;
			travel = 0;
			if (said < 3 && ++said)
				host_log("gx: Joy-Con mouse in use (%s)\n",
					 joycon.side == PadPointerSide_Left ? "left" : "right");
		}
	}
	if (!in_use) {
		/* Out of use, what it held is let go. */
		for (unsigned i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
			if (joycon_held & buttons[i].bit)
				push(CDP_BUTTON, buttons[i].code, 0);
		joycon_held = 0;
		return 0;
	}
	if (moved || joycon.wheel_delta_y || joycon.buttons_cur != joycon_held)
		joycon_last = now;
	if (moved) {
		cursor_shown = 1;
		cursor_moved = now;
		push(CDP_MOTION, joycon.delta_x, joycon.delta_y);
	}
	if (joycon.wheel_delta_y) {
		/* A step of the stick is a notch of a wheel (53 pixels, as
		 * keys.h's wheel); the system may count in 120ths of one. */
		int w = joycon.wheel_delta_y, notches = abs(w) >= 120 ? w / 120 : w;
		static int wheel_said;

		if (wheel_said < 4 && ++wheel_said)
			host_log("gx: Joy-Con mouse: wheel %d\n", w);
		if (notches)
			push(CDP_SCROLL, 0, -notches * 53);
	}
	for (unsigned i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
		if ((joycon.buttons_cur ^ joycon_held) & buttons[i].bit) {
			cursor_shown = 1;
			cursor_moved = now;
			push(CDP_BUTTON, buttons[i].code, !!(joycon.buttons_cur & buttons[i].bit));
		}
	joycon_held = joycon.buttons_cur;
	return 1;
}
#endif

static void browser_sticks(PadState *pad, u64 now)
{
	static u64 last, last_scroll;
	static float carry_x, carry_y;
	HidAnalogStickState l = padGetStickPos(pad, 0), r = padGetStickPos(pad, 1);
	float seconds = last ? armTicksToNs(now - last) / 1e9f : 0, v[2] = { l.x / 32767.0f, -l.y / 32767.0f };
	int moving = 0;

	/* Portrait: the console is held turned, its left side up. */
	if (wl_portrait()) {
		HidAnalogStickState t = l;

		v[0] = t.y / 32767.0f;
		v[1] = t.x / 32767.0f;
		t = r;
		r.x = t.y;
		r.y = -t.x;
	}

	last = now;
	if (seconds > 0.05f)
		seconds = 0.05f;
	for (int i = 0; i < 2; i++) {
		float a = fabsf(v[i]);

		a = a < 0.15f ? 0 : (a - 0.15f) / 0.85f;
		moving |= a > 0;
		/* Up to 900 pixels a second, slowly near the middle. */
		v[i] = copysignf(a * a * 900.0f * seconds, v[i]);
	}
	if (moving) {
		cursor_shown = 1;
		cursor_moved = now;
		carry_x += v[0];
		carry_y += v[1];
		if ((int)carry_x || (int)carry_y) {
			push(CDP_MOTION, (int)carry_x, (int)carry_y);
			carry_x -= (int)carry_x;
			carry_y -= (int)carry_y;
		}
	}
	/* The right stick: sixty steps a second at most, one per picture. A
	 * step of Wayland's unit is about 13 pixels to Chromium, so the steps
	 * are fractions of one: from a fifth (150 pixels a second) just past
	 * the middle to 3.2 (2400 a second) pushed all the way. Whole units,
	 * the slowest was 800 a second and the fastest too fast to read. */
	if (armTicksToNs(now - last_scroll) > 16000000ULL &&
	    (abs(r.x) > 6000 || abs(r.y) > 6000)) {
		float sx = abs(r.x) > 6000 ? (abs(r.x) - 6000) / 26767.0f : 0;
		float sy = abs(r.y) > 6000 ? (abs(r.y) - 6000) / 26767.0f : 0;
		int fx = abs(r.x) > 6000 ? (int)((0.2f + 3.0f * sx * sx) * 256) : 0;
		int fy = abs(r.y) > 6000 ? (int)((0.2f + 3.0f * sy * sy) * 256) : 0;

		last_scroll = now;
		push(CDP_SCROLL_FINE, r.x > 0 ? fx : -fx, r.y > 0 ? -fy : fy);
	}
}

/* The page drawn at every frame while something of ours over it changes:
 * the overlay, or the pointer moving (cdp_repaint()); and for a while after
 * the console went into its dock or out of it, when the screen is made
 * again and shows nothing until it is drawn on (tv_screen()). */
#ifdef __SWITCH2__
/*
 * The pointer shown at the pace it moves whatever the page does: drawn over
 * the page's last picture by a thread of ours (glwin_repaint()) when the
 * guest has drawn nothing for POINTER_LATE_NS. Over the guest's pictures
 * only, it went at the pace of the page, which was a slow one while a page
 * loaded or ran a lot of script. The overlay the same way.
 */
/* Looked at every 4 ms; a picture when nothing was shown for 10 (ours or
 * the guest's): at 60 a second the guest's carry the pointer, slower and
 * ours go between them. Waiting 20 ms after the guest's, it was late. */
#define POINTER_TICK_NS 4000000ULL
#define POINTER_LATE_NS 10000000ULL

static volatile int painter_works;   /* glwin_repaint() has shown the screen */

static void pointer_painter(void *arg)
{
	u64 shown = 0, report = 0, ours = 0;
	int failures = 0;
	unsigned pictures = 0;

	(void)arg;
	for (;;) {
		u64 now_ns = host_now_ns();
		u64 moved = cursor_moved;
		int open = overlay_is_open();

		if (now_ns - report > 10000000000ULL) {
			if (pictures)
				host_log("gx: gl: %u pictures of ours in 10 s (the pointer, the overlay)\n", pictures);
			pictures = 0;
			report = now_ns;
		}
		svcSleepThread(POINTER_TICK_NS);
		if ((moved == shown && !open) || now_ns - gl_last_ns < POINTER_LATE_NS ||
		    now_ns - ours < POINTER_LATE_NS)
			continue;
		if (glwin_repaint()) {
			shown = moved;
			ours = host_now_ns();
			failures = 0;
			pictures++;
			if (!painter_works) {
				painter_works = 1;
				host_log("gx: gl: the pointer is shown apart from the page\n");
			}
		} else if (++failures == 50 && painter_works) {
			/* Back to the page's pictures (update_repaint()). */
			painter_works = 0;
			host_log("gx: gl: the pointer is no longer shown apart\n");
		}
	}
}

static void pointer_painter_start(void)
{
	static Thread thread;
	static int started;

	if (started)
		return;
	started = 1;
	if (R_FAILED(threadCreate(&thread, pointer_painter, NULL, NULL, 0x100000, 0x2C, -2))) {
		host_log("gx: no thread for the pointer\n");
		return;
	}
	svcSetThreadCoreMask(thread.handle, -3, cores);
	know_thread(thread.handle, "pointer");
	threadStart(&thread);
}
#endif

static void update_repaint(u64 now)
{
	static int on;
	int ours = overlay_is_open() || (cursor_moved && armTicksToNs(now - cursor_moved) < 500000000ULL);
	int want = (screen_changed && armTicksToNs(now - screen_changed) < 2000000000ULL);

#ifdef __SWITCH2__
	pointer_painter_start();
	/* Shown by our thread: the page need not be drawn for it. */
	if (painter_works)
		ours = 0;
#endif
	want |= ours;
	if (want != on) {
		cdp_repaint(want);
		on = want;
	}
}

static const uint32_t *gl_cursor(int *x, int *y, int *width, int *height)
{
	if (!cursor_shown || overlay_is_open() || !wl_pointer_at(x, y))
		return NULL;
	return overlay_cursor(width, height);
}

/* The arrow key the left stick is pushed to, as Android makes one of a game
 * controller's stick; the one it is at stays until the stick is well back. */
static int stick_arrow(PadState *pad)
{
	static int at;
	HidAnalogStickState s = padGetStickPos(pad, 0);
	int along = at == 103 ? s.y : at == 108 ? -s.y : at == 105 ? -s.x : at == 106 ? s.x : 0;

	if (along > 10000)
		return at;
	if (abs(s.x) < 16384 && abs(s.y) < 16384)
		at = 0;
	else if (abs(s.x) > abs(s.y))
		at = s.x > 0 ? 106 : 105;
	else
		at = s.y > 0 ? 103 : 108;
	return at;
}

/* The pad as a TV's remote control (-T), for apps that know no pointer: the
 * arrows, OK and Back, and the keys of a player. The last key pressed counts,
 * for as long as it is held (wl.c repeats it). */
static void tv_buttons(PadState *pad, u64 down, u64 now, struct cdp_input *in)
{
	static const struct { u64 buttons; int key; } keys[] = {
		{ HidNpadButton_Up, 103 },
		{ HidNpadButton_Down, 108 },
		{ HidNpadButton_Left, 105 },
		{ HidNpadButton_Right, 106 },
		{ HidNpadButton_L | HidNpadButton_ZL, 168 },   /* rewind */
		{ HidNpadButton_R | HidNpadButton_ZR, 208 },   /* fast forward */
		{ HidNpadButton_A, 28 },   /* OK: held, it opens a menu */
	};
	static unsigned were;
	static int held;
	u64 buttons = padGetButtons(pad);
	int stick = stick_arrow(pad), pressed = 0, released = 0;

	for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		int on = (buttons & keys[i].buttons) || stick == keys[i].key;

		if (on && !(were & 1U << i))
			pressed = keys[i].key;
		if (!on && held == keys[i].key)
			released = 1;
		were = on ? were | 1U << i : were & ~(1U << i);
	}
	if (held && (pressed || released)) {
		push(CDP_KEY_UP, held, 0);
		held = 0;
	}
	if (pressed) {
		cursor_hide(now);
		push(CDP_KEY_DOWN, pressed, 0);
		held = pressed;
	}
	if (held)   /* it goes on repeating, and the stick is no button */
		button_until = host_now_ns() + BUTTON_BOOST_NS;
	if (down & HidNpadButton_B) {
		in->type = CDP_KEY;
		in->x = 1;   /* Escape */
	} else if ((down & HidNpadButton_Plus) && !picture_placed()) {
		/* It quits, as in other homebrew; with a player open it is one of its keys. */
		__atomic_store_n(&quit_wanted, 1, __ATOMIC_SEQ_CST);
	} else if (down & (HidNpadButton_X | HidNpadButton_Plus)) {
		in->type = CDP_KEY;
		in->x = 164;   /* play or pause */
	}
}

static int poll_input(struct cdp_input *in)
{
	static PadState pad;
	static int ready, touch_scaled, overlay_finger;
	static u64 last_scroll, arrow_button;
	static int arrow;   /* the arrow key held, and the button that holds it */
	HidTouchScreenState touch = { 0 };
	HidAnalogStickState left, right;
	u64 down, now = armGetSystemTick();
	int dy;

	if (!ready) {
		padInitializeAny(&pad);
#ifdef __SWITCH2__
		/* its touches in the window's pixels */
		Result rc = hidSetTouchScreenOutputRanges(WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT);

		touch_scaled = R_SUCCEEDED(rc);
		if (!touch_scaled)
			host_log("gx: the touch screen keeps its own pixels (0x%x)\n", rc);
#endif
		hidInitializeTouchScreen();
		ready = 1;
	}
	memset(in, 0, sizeof(*in));
	if (wayland && !tv_mode) {
		/* A page wants a file: the picker (overlay.c), over anything. */
		if (cdp_file_wanted()) {
			overlay_close();
			game_release();
			overlay_picker_open();
		}
		update_repaint(now);
	}

	/* The fingers on the touch screen, each told apart (two pinch: the page
	 * zooms). Without a window, only the first. */
	{
		static struct {
			int used, x, y;
			u32 id;
		} fingers[WL_FINGERS];
		int count = hidGetTouchScreenStates(&touch, 1) ? (int)touch.count : 0, any = 0;
		int xs[16], ys[16];

		if (count > 16)
			count = 16;
		if (!wayland && count > 1)
			count = 1;
		for (int i = 0; i < count; i++) {
			xs[i] = touch.touches[i].x;
			ys[i] = touch.touches[i].y;
#ifdef __SWITCH2__
			/* In its own pixels, it is not known for every program
			 * whether those are 1280 x 720, as on the Switch, or
			 * 1920 x 1080: a touch past 1280 or 720 says. */
			if (!touch_scaled) {
				static int touch_width = 1280, touch_height = 720;

				if (xs[i] >= touch_width || ys[i] >= touch_height) {
					touch_width = 1920;
					touch_height = 1080;
					host_log("gx: the touch screen is in 1920 x 1080 pixels\n");
				}
				xs[i] = xs[i] * WL_SCREEN_WIDTH / touch_width;
				ys[i] = ys[i] * WL_SCREEN_HEIGHT / touch_height;
			}
#endif
			/* Portrait: the picture's top is on the screen's left (gl_screen()). */
			if (wayland && wl_portrait()) {
				int t = xs[i];

				xs[i] = WL_SCREEN_HEIGHT - 1 - ys[i];
				ys[i] = t;
			}
		}
		for (int f = 0; f < WL_FINGERS; f++)
			any |= fingers[f].used;
		if (count) {
			cursor_hide(now);
			/* A finger put down while the overlay is open is the
			 * overlay's, and all of them until they are lifted. */
			if (!any && !overlay_finger && overlay_is_open()) {
				overlay_finger = 1;
				return overlay_chose(overlay_touch(xs[0], ys[0]), in);
			}
			if (overlay_finger)
				return 0;
		} else {
			overlay_finger = 0;
		}
		/* Lifted. */
		for (int f = 0; f < WL_FINGERS; f++) {
			int still = 0;

			for (int i = 0; i < count && fingers[f].used; i++)
				still |= touch.touches[i].finger_id == fingers[f].id;
			if (fingers[f].used && !still) {
				fingers[f].used = 0;
				push_touch(CDP_TOUCH_UP, f, fingers[f].x, fingers[f].y);
			}
		}
		/* Put down, or moved. */
		for (int i = 0; i < count; i++) {
			int f = -1;

			for (int j = 0; j < WL_FINGERS && f < 0; j++)
				if (fingers[j].used && fingers[j].id == touch.touches[i].finger_id)
					f = j;
			if (f < 0) {
				for (int j = 0; j < WL_FINGERS && f < 0; j++)
					if (!fingers[j].used)
						f = j;
				if (f < 0)
					continue;   /* more fingers than are told apart */
				fingers[f].used = 1;
				fingers[f].id = touch.touches[i].finger_id;
				fingers[f].x = xs[i];
				fingers[f].y = ys[i];
				push_touch(CDP_TOUCH_DOWN, f, xs[i], ys[i]);
			} else if (abs(xs[i] - fingers[f].x) + abs(ys[i] - fingers[f].y) >= 2) {
				fingers[f].x = xs[i];
				fingers[f].y = ys[i];
				push_touch(CDP_TOUCH_MOVE, f, xs[i], ys[i]);
			}
		}
		/* The pad is not looked at while fingers are down. */
		if (count || any)
			return 0;
	}

	if (wayland && !overlay_is_open())
		keyboard_poll();
	padUpdate(&pad);
	down = padGetButtonsDown(&pad);
	if (down)
		button_until = host_now_ns() + BUTTON_BOOST_NS;
	/* + opens the overlay (overlay.c), which has the pad until it closes;
	 * held, in controller mode, where a short press is Start. */
	if (wayland && !tv_mode && !overlay_is_open() &&
	    (overlay_mode() == OVERLAY_CONTROLLER ? gamepad_plus(&pad, down) :!!(down & HidNpadButton_Plus))) {
		game_release();
		gamepad_input(&pad, 1);
		overlay_open(wl_full_screen());
		return 0;
	}
	if (wayland && overlay_is_open()) {
		overlay_full_screen(wl_full_screen());
		return overlay_chose(overlay_pad(down), in);
	}
#ifdef __SWITCH2__
	/* A Joy-Con slid as a mouse: its triggers are its buttons. */
	if (wayland && overlay_mode() != OVERLAY_CONTROLLER && joycon_mouse(&pad, now))
		down &= ~(HidNpadButton_L | HidNpadButton_R | HidNpadButton_ZL | HidNpadButton_ZR);
#endif
	if (tv_mode) {
		tv_buttons(&pad, down, now, in);
		return in->type != CDP_NONE;
	}
	if (wayland && overlay_mode() == OVERLAY_KEYBOARD_MOUSE) {
		game_input(&pad);
		return 0;
	}
	if (game_held)
		game_release();
	if (wayland && overlay_mode() == OVERLAY_CONTROLLER) {
		gamepad_input(&pad, 0);
		return 0;
	}
	if (wayland) {
		u64 up = padGetButtonsUp(&pad);

		browser_sticks(&pad, now);
		/* A is the mouse's button while the pointer is shown, held as
		 * long as A is (a drag). */
		if (cursor_shown && (down & HidNpadButton_A)) {
			push(CDP_BUTTON, 0x110, 1);
			a_is_click = 1;
			down &= ~HidNpadButton_A;
		}
		if (a_is_click && (up & HidNpadButton_A)) {
			push(CDP_BUTTON, 0x110, 0);
			a_is_click = 0;
		}
		/* And ZR its right button (the page's menu), which the browser
		 * has no other use for. */
		if (cursor_shown && (down & HidNpadButton_ZR)) {
			push(CDP_BUTTON, 0x111, 1);
			zr_is_click = 1;
			cursor_moved = now;
		}
		if (arrow && !(padGetButtons(&pad) & arrow_button)) {
			push(CDP_KEY_UP, arrow, 0);
			arrow = 0;
		}
		if (zr_is_click && (up & HidNpadButton_ZR)) {
			push(CDP_BUTTON, 0x111, 0);
			zr_is_click = 0;
		}
		if (down & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right))
			cursor_hide(now);
	}
	if (down & HidNpadButton_B) {
		in->type = CDP_BACK;
	} else if (down & HidNpadButton_X) {
		in->type = CDP_RELOAD;
	} else if (down & HidNpadButton_R) {
		in->type = CDP_ENTER;
	} else if (down & HidNpadButton_L) {
		in->type = CDP_BACKSPACE;
	} else if (wayland && (down & HidNpadButton_A)) {
		/* What has the focus is chosen: a link is followed, a button
		 * pressed, and text gets the keyboard. */
		in->type = CDP_ACTIVATE;
	} else if (wayland && (down & HidNpadButton_Y)) {
		/* The keyboard, on the address of the window. */
		in->type = CDP_KEYBOARD;
	} else if (wayland && (down & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left |
				       HidNpadButton_Right))) {
		/* The arrow keys, which move the focus from one thing of the
		 * page to the next in that direction (Chromium is started with
		 * --enable-spatial-navigation); held for as long as the button
		 * is (wl.c repeats them). */
		if (arrow)
			push(CDP_KEY_UP, arrow, 0);
		arrow_button = down & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left |
				       HidNpadButton_Right);
		arrow = (down & HidNpadButton_Up) ? 103 : (down & HidNpadButton_Down) ? 108 :
			(down & HidNpadButton_Left) ? 105 : 106;
		/* Portrait, the console turned: its up is the picture's right. */
		if (wl_portrait())
			arrow = arrow == 103 ? 106 : arrow == 106 ? 108 : arrow == 108 ? 105 : 103;
		push(CDP_KEY_DOWN, arrow, 0);
	} else if (wayland && (down & (HidNpadButton_B | HidNpadButton_X))) {
		/* Nothing: the window has buttons of its own for those. */
	} else if (down & HidNpadButton_Y) {
		if (ask_text("Address", "https://", in->text, sizeof(in->text)))
			in->type = CDP_NAVIGATE;
	} else if (down & HidNpadButton_A) {
		if (ask_text("Text to type", "", in->text, sizeof(in->text)))
			in->type = CDP_TEXT;
	} else if (down & (HidNpadButton_Up | HidNpadButton_Down)) {
		in->type = CDP_SCROLL;
		in->y = (down & HidNpadButton_Down) ? 240 : -240;
	} else if (!wayland && armTicksToNs(now - last_scroll) > 16000000ULL) {
		/* The sticks, sixty times a second while they are pushed: at
		 * most one step per picture the screen can show. */
		left = padGetStickPos(&pad, 0);
		right = padGetStickPos(&pad, 1);
		dy = abs(left.y) > abs(right.y) ? left.y : right.y;
		if (abs(dy) > 6000) {
			last_scroll = now;
			in->type = CDP_SCROLL;
			in->y = -dy / 1200;
		}
	}
	return in->type != CDP_NONE;
}

int host_input(struct cdp_input *in)
{
	host_tick();
	if (!queue_count && poll_input(in))
		return 1;
	if (!queue_count)
		return 0;
	*in = queued[queue_head];
	queue_head = (queue_head + 1) % QUEUED;
	queue_count--;
	return 1;
}

static const char *export_path;   /* a guest file to copy to sdmc:/gx when the guest exits */

static void export_file(void)
{
	static char buf[1 << 16];
	const char *name = export_path ? strrchr(export_path, '/') : NULL;
	char host[512];
	FILE *out;
	long n;
	int in;

	if (!name)
		return;
	in = lkl_sys_open(export_path, LKL_O_RDONLY, 0);
	if (in < 0) {
		host_log("gx: the guest left no %s\n", export_path);
		return;
	}
	snprintf(host, sizeof(host), GX_DIR "%s", name);
	out = fopen(host, "wb");
	while (out && (n = lkl_sys_read(in, buf, sizeof(buf))) > 0)
		fwrite(buf, 1, n, out);
	if (out)
		fclose(out);
	host_log("gx: %s copied to %s\n", export_path, host);
	if (strlen(host) > 4 && !strcmp(host + strlen(host) - 4, ".png"))
		show_picture(host);
}

/* ---------- aborts ---------- */

extern char _start[];

/* These replace libnx's and newlib's, which end the process on the spot: an
 * abort of host code (libnx, Mesa, newlib) would otherwise leave no trace. */
static void report_kernel_use(void);

/* Only the thread that aborted stops: the others may still say something. */
static NX_NORETURN void stop_here(void)
{
	report_kernel_use();
	host_log("This thread stops here. Press + to quit.\n");
	sync_log();
	crashed = 1;
	for (;;)
		svcSleepThread(1000000000ULL);
}

void diagAbortWithResult(Result res)
{
	/* Not on the screen if it is the console that fails: this very thread
	 * is the one that would have shown it. */
	if (res == MAKERESULT(Module_Libnx, LibnxError_BadGfxDequeueBuffer))
		console_on = SCREEN_GIVEN;
	host_log("\ngx: the host aborted with result %#x (module %u, description %u), called from %p"
		 " (gx is at %p)\n",
		 res, R_MODULE(res), R_DESCRIPTION(res), __builtin_return_address(0), _start);
	stop_here();
	__builtin_unreachable();
}

void abort(void)
{
	host_log("\ngx: the host called abort(), from %p\n", __builtin_return_address(0));
	stop_here();
	__builtin_unreachable();
}

/* ---------- sysroot import ---------- */

static int import_tree(const char *host, const char *guest)
{
	static char buf[1 << 16];
	DIR *d = opendir(host);
	struct dirent *e;

	if (!d) {
		host_log("gx: cannot read %s\n", host);
		return -1;
	}
	while ((e = readdir(d))) {
		char hp[768], gp[768];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		snprintf(hp, sizeof(hp), "%s/%s", host, e->d_name);
		snprintf(gp, sizeof(gp), "%s/%s", guest, e->d_name);
		if (stat(hp, &st))
			continue;
		if (S_ISDIR(st.st_mode)) {
			lkl_sys_mkdir(gp, 0755);
			import_tree(hp, gp);
		} else if (S_ISREG(st.st_mode)) {
			FILE *in = fopen(hp, "rb");
			int out = lkl_sys_open(gp, LKL_O_WRONLY | LKL_O_CREAT | LKL_O_TRUNC, 0755);
			size_t n;

			if (!in || out < 0) {
				host_log("gx: cannot import %s (%d)\n", hp, out);
				if (in)
					fclose(in);
				continue;
			}
			while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
				lkl_sys_write(out, buf, n);
			fclose(in);
			lkl_sys_close(out);
		}
	}
	closedir(d);
	return 0;
}

/* ---------- the menu and the run ---------- */

#define MAX_COMMANDS 24
#define MAX_ARGS 64

static char commands[MAX_COMMANDS][4096];
static const char *root_image_name;   /* @<image>: an ext4 image next to the program as the root */
static const char *profile_name;      /* =<image>: one that is the guest's /root, and written */
static int cpu_count;                 /* -c<n>: processors the guest is told about */
static const char *experiment = "";   /* -x<letters>: b no kernel priority, h the kernel tickless */
static int command_count;
static char *guest_argv[MAX_ARGS + 1];
static int guest_argc;

static void read_commands(void)
{
	FILE *f = fopen(GX_DIR "/launch.txt", "r");
	char line[4096];

	/* What the launcher (gx/launcher) chose, once: it then loaded us in its
	 * place. Started otherwise, programs.txt as before. */
	if (f) {
		if (fgets(line, sizeof(line), f)) {
			line[strcspn(line, "\r\n")] = 0;
			if (line[0])
				strcpy(commands[command_count++], line);
		}
		fclose(f);
		remove(GX_DIR "/launch.txt");
		if (command_count)
			return;
	}
	f = fopen(GX_DIR "/programs.txt", "r");

	while (f && command_count < MAX_COMMANDS && fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (line[0] && line[0] != '#')
			strcpy(commands[command_count++], line);
	}
	if (f)
		fclose(f);
	/* No list: the default, without a menu (see main()). */
	if (!command_count) {
		strcpy(commands[0], DEFAULT_COMMAND);
		command_count = 1;
	}
}

/* The system's error dialog, over the browser's last picture. */
static void say_crashed(void)
{
	ErrorApplicationConfig c;
	int damaged = profile_damaged();

	if (R_FAILED(errorApplicationCreate(&c,
			damaged ? "Stremio's saved data is damaged."
			: ran_out ? "Stremio ran out of memory and has to close."
				: "Stremio stopped working and has to close.",
			damaged ? "Delete /switch/nx2-stremio/stremio-data.ext4 from the SD card, start Stremio again "
				  "and sign in.\n\nThe log is sdmc:/switch/nx2-stremio/log.txt."
				: "The log is sdmc:/switch/nx2-stremio/log.txt.")))
		return;
	errorApplicationShow(&c);
}

/* Returns the command chosen with the d-pad and A, or -1 if + was pressed. */
static int menu(PadState *pad)
{
	int choice = 0, drawn = -1;

	while (appletMainLoop()) {
		u64 down;

		if (drawn != choice) {
			consoleClear();
			printf("Stremio\n\n");
			for (int i = 0; i < command_count; i++) {
				/* "[label] command" shows as its label. */
				char *end = commands[i][0] == '[' ? strchr(commands[i], ']') : NULL;

				if (end)
					printf(" %c %.*s\n", i == choice ? '>' : ' ',
					       (int)(end - commands[i] - 1), commands[i] + 1);
				else
					printf(" %c %.74s\n", i == choice ? '>' : ' ', commands[i]);
			}
			printf("\nUp/Down: choose   A: run   +: quit\n");
			drawn = choice;
		}
		consoleUpdate(NULL);
		padUpdate(pad);
		down = padGetButtonsDown(pad);
		if (down & HidNpadButton_Plus)
			return -1;
		if (down & HidNpadButton_A)
			return choice;
		if (down & HidNpadButton_AnyDown)
			choice = (choice + 1) % command_count;
		if (down & HidNpadButton_AnyUp)
			choice = (choice + command_count - 1) % command_count;
		svcSleepThread(16666666ULL);
	}
	return -1;
}

static void kernel_print(const char *str, int len)
{
	host_console_write(2, str, len);
}

/* Lets a thread run on any of the three cores, keeping the one it prefers.
 * Horizon does not share a core between threads of one priority: whoever runs
 * keeps it until it waits for something, and the others tied to that core
 * wait for as long. A start that hung now and then, + doing nothing, was
 * that: the main thread, the kernel's threads and ours were all tied to one
 * core. */
static void free_cores(Handle thread)
{
	svcSetThreadCoreMask(thread, -3, cores);
}

static lkl_thread_t (*kernel_thread_create)(void (*)(void *), void *);

static lkl_thread_t create_kernel_thread(void (*fn)(void *), void *arg)
{
	lkl_thread_t t = kernel_thread_create(fn, arg);

	/* What nx_host.c hands out is a Thread of libnx. */
	if (t) {
		free_cores(((Thread *)t)->handle);
		know_thread(((Thread *)t)->handle, "kernel");
	}
	return t;
}

/* What a syscall of the kernel costs here, alone and with a second thread
 * making them at the same time: the floor under everything the guest does. */
static volatile int bench_other_run;

static void bench_other(void *arg)
{
	host_in_kernel(1);
	while (bench_other_run)
		lkl_sys_getppid();
	bench_other_run = -1;
	host_thread_exit();
}

/* The floor: two threads that wake each other in turn, with what LKL's
 * semaphores are made of (a mutex and a condition variable). */
static struct { Mutex m; CondVar cv; int turn; } pingpong;

static void bench_pong(void *arg)
{
	int n = (int)(long)arg;

	for (int i = 0; i < n; i++) {
		mutexLock(&pingpong.m);
		while (pingpong.turn != 1)
			condvarWait(&pingpong.cv, &pingpong.m);
		pingpong.turn = 0;
		condvarWakeAll(&pingpong.cv);
		mutexUnlock(&pingpong.m);
	}
	host_thread_exit();
}

static void bench_pingpong(void)
{
	int n = 1000;
	uint64_t t0;

	mutexInit(&pingpong.m);
	condvarInit(&pingpong.cv);
	if (host_thread_start(bench_pong, (void *)(long)n))
		return;
	t0 = host_now_ns();
	for (int i = 0; i < n; i++) {
		mutexLock(&pingpong.m);
		pingpong.turn = 1;
		condvarWakeAll(&pingpong.cv);
		while (pingpong.turn != 0)
			condvarWait(&pingpong.cv, &pingpong.m);
		mutexUnlock(&pingpong.m);
	}
	host_log("gx: a thread wakes another in %lu ns\n",
		 (unsigned long)((host_now_ns() - t0) / n / 2));
}

static void bench_clock(const char *where)
{
	host_log("gx: %s: the processor runs at about %u MHz\n", where, processor_mhz());
}

static void bench_syscalls(void)
{
	uint64_t t0;
	int n = 2000;

	bench_clock("one thread");
	bench_pingpong();
	host_in_kernel(1);
	lkl_sys_getppid();
	t0 = host_now_ns();
	for (int i = 0; i < n; i++)
		lkl_sys_getppid();
	host_log("gx: a syscall of the kernel takes %lu ns alone\n",
		 (unsigned long)((host_now_ns() - t0) / n));
	bench_other_run = 1;
	if (host_thread_start(bench_other, NULL))
		return;
	svcSleepThread(20000000ULL);
	{
		extern unsigned long nx_counts[6];
		unsigned long before[6], calls = 0;

		memcpy(before, nx_counts, sizeof(before));
		t0 = host_now_ns();
		for (int i = 0; i < n; i++)
			lkl_sys_getppid();
		host_log("gx: and %lu ns with another thread making them too\n",
			 (unsigned long)((host_now_ns() - t0) / n));
		/* Both threads' calls: about twice ours. */
		calls = 2 * n;
		host_log("gx: per syscall then: %lu.%02lu sem_up, %lu.%02lu sem_down (%lu.%02lu waited), "
			 "%lu.%02lu timer_set, %lu.%02lu mutex_lock, %lu thread_create\n",
			 (nx_counts[0] - before[0]) / calls, (nx_counts[0] - before[0]) * 100 / calls % 100,
			 (nx_counts[1] - before[1]) / calls, (nx_counts[1] - before[1]) * 100 / calls % 100,
			 (nx_counts[2] - before[2]) / calls, (nx_counts[2] - before[2]) * 100 / calls % 100,
			 (nx_counts[3] - before[3]) / calls, (nx_counts[3] - before[3]) * 100 / calls % 100,
			 (nx_counts[4] - before[4]) / calls, (nx_counts[4] - before[4]) * 100 / calls % 100,
			 nx_counts[5] - before[5]);
	}
	bench_other_run = 0;
	while (bench_other_run != -1)
		svcSleepThread(1000000ULL);
	host_in_kernel(0);
}

/* The console's language, as a desktop has its own: "LANG=pt_BR". */
static void set_language(char *out, size_t size)
{
	/* What the console calls by its script, and Android by a country. */
	static const char *const others[][2] = { { "zh-Hans", "zh-CN" }, { "zh-Hant", "zh-TW" } };
	union {
		u64 code;
		char text[sizeof(u64) + 1];
	} tag = {};
	const char *name = tag.text;
	Result rc = setInitialize();

	if (R_SUCCEEDED(rc)) {
		rc = setGetSystemLanguage(&tag.code);
		setExit();
	}
	if (R_FAILED(rc)) {   /* English then */
		host_log("gx: the console does not say its language (0x%x)\n", rc);
		name = "en-US";
	}
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		if (!strcmp(name, others[i][0]))
			name = others[i][1];
	host_log("gx: language: %s\n", name);
	snprintf(out, size, "LANG=%s", name);
	for (char *c = out; (c = strchr(c, '-'));)
		*c = '_';
}

static void run(void *arg)
{
	static char zone[4 + sizeof(((TimeLocationName *)0)->name)] = "TZ=";
	static char language[16];
	static char *guest_env[] = {
		zone, language, "PATH=/bin:/usr/bin", "HOME=/root", "TMPDIR=/tmp",
		"LD_LIBRARY_PATH=/usr/lib/java/dex/android_translation_layer/natives:/usr/lib/art:/usr/lib",
		"ANDROID_APP_DATA_DIR=/root/d", "ATL_SKIP_NATIVES_EXTRACTION=1",
		"ATL_DISABLE_WINDOW_DECORATIONS=1", "ATL_IS_TELEVISION=1", "XDG_RUNTIME_DIR=/run", "WAYLAND_DISPLAY=wayland-0",
		"GDK_BACKEND=wayland", "GSK_RENDERER=cairo", "GTK_A11Y=none", "GSETTINGS_BACKEND=memory",
		"NODE_OPTIONS=--jitless", "GIO_USE_NETWORK_MONITOR=base",
		/* Java's core library, compiled ahead of time (artcore.cc). */
		"ART_CORE_OAT=/usr/lib/java/dex/art/oat/arm64/core.odex",
		"GX_VERSION=" GX_VERSION,   /* stremio-start compares the image's */
		NULL,
	};
	struct __lkl__kernel_timespec now = { .tv_sec = time(NULL) };
	long params[6] = { LKL_CLOCK_REALTIME, (long)&now };
	int ret, net_id = -1, disk_id = -1, profile_id = -1;
	TimeLocationName place;
	Result rc = timeGetDeviceLocationName(&place);

	if (R_SUCCEEDED(rc))
		snprintf(zone, sizeof(zone), "TZ=%.*s", (int)sizeof(place.name), place.name);
	else   /* clocks show UTC then */
		host_log("gx: the console does not say its time zone (0x%x)\n", rc);
	set_language(language, sizeof(language));
	host_log("gx: starting the kernel (%s)\n", strchr(experiment, 'h') ? KERNEL_ARGS_NOHZ : KERNEL_ARGS);
	/* Where LKL's virtio devices tell the kernel they exist. */
	lkl_host_ops.virtio_devices = lkl_virtio_devs;
	/* The kernel's messages go where ours do. The function nx_host.c has
	 * for them writes to the console whether there is one or not, and the
	 * console's memory is gone once a program has the screen: a kernel
	 * warning in the middle of a web page then stopped everything. */
	lkl_host_ops.print = kernel_print;
	kernel_thread_create = lkl_host_ops.thread_create;
	lkl_host_ops.thread_create = create_kernel_thread;
	ret = lkl_init(&lkl_host_ops);
	if (!ret)
		net_id = net_add();
	if (!ret && root_image_name) {
		char path[512];

		snprintf(path, sizeof(path), GX_DIR "/%s", root_image_name);
		if (image_open(&root_image, path, FsOpenMode_Read))
			disk_id = lkl_disk_add(&root_disk);
		if (disk_id < 0) {
			host_log("gx: cannot use %s as a disk (%d)\n", path, disk_id);
			host_exit(1);
		}
	}
	/* The profile is an image; the downloads are a folder of the card (hostfs_nx.c). */
	if (hostfs_nx_init())
		host_log("gx: the SD card cannot be shared with the kernel: no downloads folder\n");
	if (!ret && profile_name && disk_id >= 0) {
		snprintf(old_profile_path, sizeof(old_profile_path), GX_DIR "/%s", profile_name);
		if (image_open(&profile_image, old_profile_path, FsOpenMode_Read | FsOpenMode_Write | FsOpenMode_Append)) {
			s64 size = 0;
			Result rc;

			if (profile_damaged())
				host_log("gx: %s is damaged: replace it\n", old_profile_path);
			rc = fsFileGetSize(&profile_image, &size);
			if (R_SUCCEEDED(rc) && size < PROFILE_SIZE)
				rc = fsFileSetSize(&profile_image, PROFILE_SIZE);
			if (R_FAILED(rc))
				host_log("gx: %s cannot be made larger (%#x)\n", old_profile_path, rc);
			profile_id = lkl_disk_add(&profile_disk);
		}
		if (profile_id < 0)
			host_log("gx: cannot use %s as a disk: nothing will be kept\n", old_profile_path);
	}
	if (!ret)
		ret = lkl_start_kernel(strchr(experiment, 'h') ? KERNEL_ARGS_NOHZ : KERNEL_ARGS);
	if (ret) {
		host_log("gx: the kernel did not start (%d)\n", ret);
		host_exit(1);
	}
	kernel_running = 1;
	/* The kernel has no clock to read the date from and starts in 1970. */
	lkl_syscall(__lkl__NR_clock_settime, params);
	if (net_id >= 0)
		net_up(net_id);

	if (disk_id >= 0) {
		static const char node[] = "/gx-root-disk", mnt[] = "/gx-root";
		long mknod_args[6] = { LKL_AT_FDCWD, (long)node, LKL_S_IFBLK | 0600 };
		uint32_t dev = 0;

		/* By hand rather than with lkl_mount_dev(): LKL's wrappers pass
		 * the device number as a dev_t, which is 16 bits here and loses
		 * the major number of virtio disks. */
		ret = lkl_get_virtio_blkdev(disk_id, 0, &dev);
		mknod_args[3] = dev;
		if (!ret)
			ret = lkl_syscall(__lkl__NR_mknodat, mknod_args);
		if (!ret)
			ret = lkl_sys_mkdir(mnt, 0755);
		if (!ret)
			ret = lkl_sys_mount((char *)node, (char *)mnt, "squashfs", LKL_MS_RDONLY, NULL);
		/* Before the root is the root: its /root is where the profile
		 * goes, and nothing can be made on a root that is read-only. */
		if (!ret)
			mount_home(profile_id);
		if (!ret)
			ret = lkl_sys_chroot(mnt);
		if (!ret)
			ret = lkl_sys_chdir("/");
		if (ret) {
			host_log("gx: cannot mount %s (%d)\n", root_image_name, ret);
			host_exit(1);
		}
		host_log("gx: root is %s\n", root_image_name);
	} else {
		host_log("gx: copying %s\n", GX_DIR "/sysroot");
		if (import_tree(GX_DIR "/sysroot", ""))
			host_exit(1);
	}
	populate_root();
	if (wayland && !tv_mode) {
		/* Before the browser looks for controllers, which it does once. */
		gamepad_create();
		overlay_bindings(game_bindings);
	}
	/* The card reads large pieces far faster than small ones, and what is
	 * read is mostly whole programs and libraries. */
	for (int i = 0; i < 2; i++) {
		int fd = lkl_sys_open(i ? "/sys/block/vdb/queue/read_ahead_kb" : "/sys/block/vda/queue/read_ahead_kb",
				      LKL_O_WRONLY, 0);

		if (fd >= 0) {
			lkl_sys_write(fd, "2048\n", 5);
			lkl_sys_close(fd);
		}
	}
	if (browser) {
		unlock_profile();
		system_title_bar();
	}
	if (cpu_count)
		gx_set_cpus(cpu_count);
	if (profiling)
		bench_syscalls();
	/* Descriptors 0-2 are the console; keep the kernel from handing those
	 * numbers out. */
	for (int i = 0; i < 3; i++)
		lkl_sys_open("/tmp/.stdio", LKL_O_RDWR | LKL_O_CREAT, 0644);

	if (gmem_init() || gmem_low_init()) {
		host_log("gx: cannot set up the guest address space\n");
		host_exit(1);
	}
	/* The pipe first: it wants the descriptors Chromium knows it by. */
	if (browser && cdp_start(wayland))
		host_log("gx: cannot set up the pipe to Chromium\n");
	if (wayland && wl_start())
		host_log("gx: cannot open the Wayland display\n");
	host_log("gx: running %s\n\n", guest_argv[0]);
	gx_exec(guest_argv[0], guest_argc, guest_argv, guest_env);
	host_exit(1);
}

/* What the process costs the kernel: it keeps a record per run of pages that
 * are mapped alike, out of a store that every program on the console shares,
 * and things start failing (IPC first) when the store runs dry. */
static void report_kernel_use(void)
{
	struct kernel_use use = count_kernel_use();
	int handles = 0;

	for (int i = 0; i < MAX_SHARED_HANDLES; i++)
		handles += shared_handles[i] != 0;
	host_log("gx: kernel memory blocks: %lu (%lu guest, %lu shared, %lu heap); "
		 "%d shared objects; %lu MB of the pool free\n",
		 use.blocks, use.code, use.shared, use.heap, handles, (unsigned long)(pool_free >> 8));
	host_log("gx: guest blocks by size: %lu up to 16 KB, %lu to 256 KB, %lu to 2 MB, %lu larger; "
		 "by use: %lu nothing, %lu read, %lu write, %lu run\n",
		 use.sizes[0], use.sizes[1], use.sizes[2], use.sizes[3],
		 use.perms[0], use.perms[1], use.perms[2], use.perms[3]);
	{
		/* What the host itself uses of the heap it kept (HEAP_KEPT):
		 * all in use but the pool and the kernel's memory. */
		struct mallinfo mi = mallinfo();
		size_t used = mi.uordblks - pool_pages * GX_PAGE - kernel_mem;

		if (used > peak_host_heap)
			peak_host_heap = used;
		host_log("gx: host heap: %lu MB in use (at most %lu MB), %lu MB free in it\n",
			 (unsigned long)(used >> 20), (unsigned long)(peak_host_heap >> 20),
			 (unsigned long)(mi.fordblks >> 20));
	}
}

/* Where one thread is: paused for the time it takes to read its registers. */
static void report_where(Handle handle, const char *what)
{
	ThreadContext ctx;
	const char *name = "";
	u64 fp;
	Result rc;

	if (R_FAILED(svcSetThreadActivity(handle, ThreadActivity_Paused)))
		return;
	rc = svcGetThreadContext3(&ctx, handle);
	svcSetThreadActivity(handle, ThreadActivity_Runnable);
	if (R_FAILED(rc))
		return;
	for (int i = 0; i < GX_MAX_THREADS; i++)
		if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread &&
		    gx_tp_tab[i].thread->host_id == handle)
			name = gx_tp_tab[i].thread->name;
	host_log(" thread %#x (%s%s%s)\n", handle, what, name[0] ? " " : "", name);
	report_address("pc", ctx.pc.x);
	report_address("lr", ctx.lr);
	/* Who called whom, as far as the frames of the stack tell. */
	fp = ctx.fp;
	for (int depth = 0; depth < 10; depth++) {
		MemoryInfo info;
		u32 page_info;
		u64 next, lr;

		if (!fp || (fp & 15) || R_FAILED(svcQueryMemory(&info, &page_info, fp)) ||
		    !(info.perm & Perm_R) || fp + 16 > info.addr + info.size)
			break;
		next = ((u64 *)fp)[0];
		lr = ((u64 *)fp)[1];
		if (!lr)
			break;
		report_address("  from", lr);
		if (next <= fp)
			break;
		fp = next;
	}
}

/* Everything has stopped: where every thread is, for gx.map to give names to
 * the addresses in the host (they are counted from where gx is loaded). */
static void report_stuck(void)
{
	Handle self = threadGetCurHandle();

	host_log("gx: where the threads are (gx is loaded at %p):\n", _start);
	for (int i = 0; i < MAX_KNOWN; i++)
		if (known[i].handle && known[i].handle != self)
			report_where(known[i].handle, known[i].what);
	host_log("gx: that was all of them\n");
	sync_log();
}

/* Asks the kernel how its memory is, when the watchdog says so: on a thread
 * of its own, since a kernel that has stopped never answers and whoever asks
 * waits with it. */
static volatile int kernel_asked, leaving, left;

static void kernel_probe(void *arg)
{
	for (;;) {
		if (kernel_asked) {
			if (kernel_running)
				gx_check_kernel_memory(profiling);
			kernel_asked = 0;
		}
		if (leaving && !left) {
			/* The user quits: what the kernel still has in memory of
			 * the profile goes to its image first. Asked here because
			 * the main thread cannot ask the kernel anything. */
			long none[6] = { 0 };

			if (profile_mounted && kernel_running)
				lkl_syscall(__lkl__NR_sync, none);
			hostfs_nx_flush();
			left = 1;
		}
		svcSleepThread(100000000ULL);
	}
}

/*
 * -p: where the processor goes. Every few milliseconds each guest thread that
 * is not in a syscall is paused for as long as it takes to read where it is;
 * every ten seconds the places seen most, by 4 KB page of code, go to the log.
 * Guest addresses are found in the "code of" lines gmem.c writes, the host's
 * in gx.map (counted from where gx is loaded).
 */
#define PROF_SLOTS 8192
static struct { uint64_t page; unsigned count; } prof[PROF_SLOTS];
static unsigned prof_samples, prof_in_syscall;

static int prof_in_host(uint64_t pc)
{
	return pc >= (uint64_t)_start && pc < (uint64_t)_start + (64UL << 20);
}

/* By page in the guest; in the host, by instruction, and who called it (an
 * address with its lowest bit set). */
static void prof_count(uint64_t pc)
{
	uint64_t page = prof_in_host(pc & ~1UL) ? pc : pc & ~0xfffUL;
	unsigned h = (unsigned)((page >> 12) * 2654435761u) % PROF_SLOTS;

	for (int i = 0; i < 64; i++, h = (h + 1) % PROF_SLOTS) {
		if (prof[h].page == page || !prof[h].page) {
			prof[h].page = page;
			prof[h].count++;
			return;
		}
	}
}

static void prof_sample(struct gx_thread *t)
{
	ThreadContext ctx;
	Result rc;

	if (!t || !t->host_id)
		return;
	if (t->nr >= 0) {
		prof_in_syscall++;
		return;
	}
	if (R_FAILED(svcSetThreadActivity((Handle)t->host_id, ThreadActivity_Paused)))
		return;
	rc = svcGetThreadContext3(&ctx, (Handle)t->host_id);
	svcSetThreadActivity((Handle)t->host_id, ThreadActivity_Runnable);
	if (R_SUCCEEDED(rc)) {
		prof_count(ctx.pc.x);
		if (prof_in_host(ctx.pc.x))
			prof_count(ctx.lr | 1);
		prof_samples++;
	}
}

static void prof_report(void)
{
	uint64_t self = (uint64_t)_start;

	host_log("gx: profile: %u samples in code, %u in syscalls; the busiest pages:\n",
		 prof_samples, prof_in_syscall);
	for (int n = 0; n < 30; n++) {
		int best = -1;

		for (int i = 0; i < PROF_SLOTS; i++)
			if (prof[i].count && (best < 0 || prof[i].count > prof[best].count))
				best = i;
		if (best < 0 || prof[best].count * 200 < prof_samples)
			break;
		if (prof_in_host(prof[best].page & ~1UL))
			host_log("  %5u  host %s+%#lx\n", prof[best].count,
				 (prof[best].page & 1) ? "called from " : "",
				 (unsigned long)((prof[best].page & ~1UL) - self));
		else if (prof[best].page & 1)
			host_log("  %5u  called from %#lx\n", prof[best].count,
				 (unsigned long)(prof[best].page & ~1UL));
		else
			host_log("  %5u  %#lx\n", prof[best].count, (unsigned long)prof[best].page);
		prof[best].count = 0;
	}
	memset(prof, 0, sizeof(prof));
	prof_samples = prof_in_syscall = 0;
}

static void profiler(void *arg)
{
	for (uint64_t next = host_now_ns() + 10000000000ULL;;) {
		svcSleepThread(3000000ULL);
		if (gx_main_thread)
			prof_sample(gx_main_thread);
		for (int i = 0; i < GX_MAX_THREADS; i++)
			if (gx_tp_tab[i].guest_tp != ~0UL && gx_tp_tab[i].thread != gx_main_thread)
				prof_sample(gx_tp_tab[i].thread);
		if (host_now_ns() >= next) {
			prof_report();
			next += 10000000000ULL;
		}
	}
}

/* Every so often, says in the log where the guest's threads are and what the
 * process costs: a guest that hangs leaves nothing else to go by. Nothing
 * here may wait on the kernel or, for long, on the lock of the log: those
 * are what hangs. */
static void watchdog(void *arg)
{
	unsigned swaps = 0;
	int told = 0;

	for (int seconds = 10;; seconds += 10) {
		int locked = 0;

		svcSleepThread(10000000000ULL);
		if (finished)
			break;
		for (int i = 0; i < 300 && !(locked = mutexTryLock(&print_lock)); i++)
			svcSleepThread(10000000ULL);
		if (locked) {
			mutexUnlock(&print_lock);
		} else {
			/* Its holder is not coming back: without it then. */
			int stage = print_stage;

			mutexInit(&print_lock);
			console_on = SCREEN_GIVEN;
			host_log("\ngx: a thread kept the log to itself for 3 s, at stage %d\n", stage);
			if (!told++)
				report_stuck();
		}
		if (profiling)
			host_log("gx: after %d s\n", seconds);
		bury_threads();
		video_report();
		if (profiling) {
#ifdef __SWITCH2__
			report_libraries();
#endif
			gmem_report();
			host_log("gx: disk: %lu MB in %lu reads, %lu ms\n", (unsigned long)(disk_read_bytes >> 20), (unsigned long)disk_reads,
				 (unsigned long)(disk_read_ns / 1000000));
			report_kernel_use();
			host_log("gx: host threads: %d\n", count_threads() + 1);   /* and this one */
			gx_report_threads();
			gx_report_syscall_cost();
			hostfs_nx_report();
		}
		say_load();
		if (gl_swaps != swaps) {
			host_log("gx: gl: %u pictures in 10 s; %u gaps over 50 ms, %u over 100, "
				 "the longest %lu ms\n", gl_swaps - swaps, gl_gaps50, gl_gaps100,
				 (unsigned long)(gl_gap_max / 1000000));
			swaps = gl_swaps;
			gl_gaps50 = gl_gaps100 = 0;
			gl_gap_max = 0;
		}
		hostfs_nx_flush();   /* what the profile gathered: on the card within 10 s */
		if (kernel_asked) {
			host_log("gx: the kernel has not answered for 10 s\n");
			if (!told++)
				report_stuck();
		} else {
			kernel_asked = 1;
		}
		sync_log();
	}
}

#ifdef __SWITCH2__
/* On the Switch 2 a fault ends the process without a word, and the browser
 * was seen to end about 13 s in, whatever it was doing: from 10 s to 30 s,
 * where every guest thread is, twice a second, so that the last of these
 * in the log is from just before. */
static void beacon(void *arg)
{
	u64 start = armGetSystemTick();

	svcSleepThread(10000000000ULL);
	while (!finished && armTicksToNs(armGetSystemTick() - start) < 30000000000ULL) {
		host_log("gx: beacon at %lu ms\n",
			 (unsigned long)(armTicksToNs(armGetSystemTick() - start) / 1000000));
		gx_report_threads();
		sync_log();
		svcSleepThread(500000000ULL);
	}
}
#endif

/* The only thread that draws: consoleUpdate() is not thread-safe, and the
 * console may stop for good in there (see console_off()). */
static void display(void *arg)
{
	for (;;) {
		int drawn;

		mutexLock(&screen_lock);
		drawn = console_on == SCREEN_START && start_ends < 2;
		if (drawn)
			start_screen_draw();
		else if (console_on == SCREEN_LOG)
			consoleUpdate(NULL);
		mutexUnlock(&screen_lock);
#ifdef __SWITCH2__
		if (console_on == SCREEN_GIVEN)
			return;   /* for good: only the Switch gets it back (console_back()) */
#endif
		if (!drawn)
			svcSleepThread(16666666ULL);
	}
}

/* Ends the process. An application (Chromium NX installed as a forwarder) has
 * to tell AM it is leaving, as the Homebrew Loader does when a program
 * returns: ended with svcExitProcess() alone, the HOME menu says "the
 * software was closed because an error occurred". AM then ends us. */
static void NX_NORETURN leave(void)
{
	AppletType type = appletGetAppletType();

	if (type == AppletType_Application || type == AppletType_SystemApplication) {
		Service *self = appletGetServiceSession_SelfController();

		if (self && serviceIsActive(self) && R_SUCCEEDED(serviceDispatch(self, 0)))
			for (int i = 0; i < 500; i++)
				svcSleepThread(10000000ULL);
	}
	svcExitProcess();
	__builtin_unreachable();
}

#ifdef __SWITCH2__
/* libounce's own way out (its runtime/init.c, __libnx_exit()), in pieces, to
 * look in between whether it went well. */
void __appInit(void);
void __nx_gpu_exit(void);
void __nx_win_exit(void);
void _serviceGuardCloseAll(void);
void _gsvSyncExit(void);
void _threadReleaseExited(void);
void NX_NORETURN __nx_exit(Result rc, LoaderReturnFn retaddr);

static volatile int handed_back;
static s32 main_priority, main_core;   /* the main thread's, as the loader had them */
static u64 main_cores;

/* A lock that a thread ended with, or a service that does not answer: the
 * process ends then, as it always did. The log is told where, unless its own
 * locks are what the main thread hangs on. */
static void guard(void *arg)
{
	for (int i = 0; i < 750 && !handed_back; i++)
		svcSleepThread(20000000ULL);
	if (handed_back)
		return;
	if (mutexTryLock(&log_file_lock)) {
		mutexUnlock(&log_file_lock);
		if (mutexTryLock(&print_lock)) {
			mutexUnlock(&print_lock);
			host_log("gx: not back to the homebrew menu: no end of it, at\n");
			report_where(envGetMainThreadHandle(), "main");
			sync_log();
		}
	}
	__real_svcExitProcess();
}

/* Ends every thread but this one and guard(). How many would not. */
static int end_threads(void)
{
	int left = 0;

	ending = 1;
	for (int tries = 0; tries < 500; tries++) {
		left = 0;
		for (int i = 0; i < MAX_THREADS; i++) {
			Handle handle = threads[i].handle;
			u32 *key = threads[i].key;
			u64 id;

			if (!handle || handle == guard_handle || R_FAILED(svcGetThreadId(&id, handle)) ||
			    R_SUCCEEDED(svcWaitSynchronizationSingle(handle, 0)))
				continue;
			left++;
			if (key)
				svcSignalProcessWideKey(key, -1);
			svcCancelSynchronization(handle);
		}
		if (!left)
			break;
		if (tries == 20)
			ending = 2;
		/* Those that wait for a lock one of the ended ones has are told
		 * so once its handle is closed. */
		if (tries >= 20)
			_threadReleaseExited();
		svcSleepThread(10000000ULL);
	}
	return left;
}

/* The guest's memory, and the heap as it was. */
static Result give_back_memory(void)
{
	const u64 pid_placeholder = 0;
	MemoryInfo info;
	u32 page_info;
	u64 released;
	void *heap;
	Result rc = 0;

	if (leaves && image_unmap(page_of((void *)image_lo), (image_hi - image_lo) / GX_PAGE))
		return MAKERESULT(Module_Libnx, LibnxError_BadInput);
	for (u64 addr = alias_lo; addr < alias_hi; addr = info.addr + info.size) {
		if (R_FAILED(rc = svcQueryMemory(&info, &page_info, addr)) ||
		    (info.type == MemType_Heap && R_FAILED(rc = svcUnmapPhysicalMemory((void *)info.addr, info.size))))
			return rc;
	}
	/* host_low_reserve()'s. */
	if (serviceIsActive(&ro) &&
	    R_FAILED(rc = serviceDispatchInOut(&ro, RO_RELEASE_JIT_CODE, pid_placeholder, released, .in_send_pid = true)))
		return rc;
	return svcSetHeapSize(&heap, heap_whole);
}

/* The first piece of the heap that something still holds on to: a service that
 * has not let go yet, or a stack. 0 if there is none. */
static u64 heap_in_use(MemoryInfo *info)
{
	u64 addr = (u64)envGetHeapOverrideAddr(), end = addr + envGetHeapOverrideSize();
	u32 page_info;

	for (; addr < end; addr = info->addr + info->size)
		if (R_FAILED(svcQueryMemory(info, &page_info, addr)) || info->type != MemType_Heap ||
		    info->perm != Perm_Rw || info->attr || info->ipc_refcount || info->device_refcount)
			return addr;
	return 0;
}

/*
 * Back to the Homebrew Menu. It runs in this process, in the memory that was
 * ours, and what we leave behind is in its way: its loader ends the process
 * over a thread it does not know, and the menu needs the whole heap. So all of
 * that goes, and is looked at before we return to the loader. Returns if it
 * cannot be: the process has to end then (leave()).
 */
static void hand_back(void)
{
	static Thread guard_thread;
	u64 begun = host_now_ns(), threads_free = 0, in_use;
	MemoryInfo info;
	int left;
	Result rc = 0;

	if (!heap_whole || R_FAILED(rc = threadCreate(&guard_thread, guard, NULL, NULL, 0x8000, 0x2B, -2))) {
		host_log("gx: not back to the homebrew menu: %s (%#x)\n",
			 heap_whole ? "no thread to watch over it" : "the heap was not made smaller", rc);
		sync_log();
		return;
	}
	guard_handle = guard_thread.handle;
	threadStart(&guard_thread);

	left = end_threads();
	/* Whoever had these is gone. */
	mutexInit(&print_lock);
	mutexInit(&log_file_lock);
	if (left) {
		host_log("gx: not back to the homebrew menu: %d threads do not end\n", left);
		report_stuck();
		return;
	}
	_threadReleaseExited();
	for (int i = 0; i < 100; i++) {
		svcGetInfo(&threads_free, InfoType_FreeThreadCount, CUR_PROCESS_HANDLE, 0);
		if (threads_free + 1 >= threads_free_before)   /* guard() */
			break;
		svcSleepThread(10000000ULL);
	}
	host_log("gx: the threads ended within %lu ms; the process may have %lu more, %lu when it began\n",
		 (host_now_ns() - begun) / 1000000, threads_free, threads_free_before);
	if (threads_free + 1 < threads_free_before)
		host_log("gx: not back to the homebrew menu: a thread is left\n");
	sync_log();   /* its own thread is gone: from here on nobody else does */
	if (threads_free + 1 < threads_free_before)
		return;

	if (serviceIsActive(&root_image.s))
		fsFileClose(&root_image);
	appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
	appletSetMediaPlaybackState(false);
	serviceClose(&audio_device);
	__nx_gpu_exit();
	__nx_win_exit();
	rc = give_back_memory();
	if (R_FAILED(rc)) {
		host_log("gx: not back to the homebrew menu: the memory cannot be given back (%#x)\n", rc);
		sync_log();
		return;
	}
	host_log("gx: back to the homebrew menu, after %lu ms\n", (host_now_ns() - begun) / 1000000);
	sync_log();
	if (log_file)
		fclose(log_file);
	log_file = NULL;
	fsdevUnmountAll();
	_serviceGuardCloseAll();
	_gsvSyncExit();
	handed_back = 1;
	threadWaitForExit(&guard_thread);
	threadClose(&guard_thread);

	/* The services let go when they come to it. */
	for (int i = 0; (in_use = heap_in_use(&info)) && i < 200; i++)
		svcSleepThread(10000000ULL);
	if (in_use) {
		__appInit();
		log_file = fopen(GX_DIR "/log.txt", "a");
		host_log("gx: not back to the homebrew menu: %#lx+%#lx of the heap is in use (type %#x, attributes %#x, "
			 "permission %#x, %u and %u references)\n", info.addr, info.size, info.type, info.attr, info.perm,
			 info.ipc_refcount, info.device_refcount);
		sync_log();
		return;
	}
	svcSetThreadPriority(CUR_THREAD_HANDLE, main_priority);
	svcSetThreadCoreMask(CUR_THREAD_HANDLE, main_core, main_cores);
	__nx_exit(0, envGetExitFuncPtr());
}
#endif

/* The start screen until Linux starts: the button pressed. */
static char start_screen_ask(PadState *pad, const char *text, long done, const char *buttons)
{
	char pressed;

	start_screen_set(text, done, buttons);
	while (appletMainLoop()) {
		padUpdate(pad);
		if ((pressed = start_screen_pressed(pad)))
			return pressed;
		svcSleepThread(16666666ULL);
	}
	leave();   /* the HOME menu closes us, and waits for the process to end */
}

static void say_and_wait(PadState *pad, const char *text)
{
	start_screen_ask(pad, text, OVERLAY_START_WAITS, "+ Close");
}

static NX_NORETURN void close_program(void)
{
	console_off();
#ifdef __SWITCH2__
	hand_back();
#endif
	leave();   /* not a return: see __libnx_initheap() */
}

/* Another version of the program is on the card now: the homebrew menu's
 * loader starts it once this one has ended. */
static NX_NORETURN void start_again(PadState *pad, const char *done)
{
	static const char program[] = GX_DIR "/" UPDATE_PROGRAM;
	char text[128];
	Result rc = envSetNextLoad(program, program);

	if (R_FAILED(rc)) {
		host_log("gx: update: the loader cannot start %s (%#x)\n", program, rc);
		snprintf(text, sizeof(text), "%s\n\nClose Stremio and start it again.", done);
		say_and_wait(pad, text);
	}
	close_program();
}

/* Shows how far the update is. Returns whether it is installed; if not and
 * why is not NULL afterwards, it failed, or else B was pressed. */
static int install_update(PadState *pad, const char **why)
{
	struct update_status s;
	char text[64];

	update_install();
	start_screen_set("Connecting", OVERLAY_START_WORKS, "B Stop");
	for (;;) {
		update_status(&s);
		if (s.state >= UPDATE_INSTALLED)
			break;
		if (s.state == UPDATE_DOWNLOADING && s.total) {
			snprintf(text, sizeof(text), "Downloading the update\n\n%lu of %lu MB", (unsigned long)(s.done >> 20),
				 (unsigned long)(s.total >> 20));
			mutexLock(&start_lock);
			strcpy(start_text, text);
			start_done = s.done * 100 / s.total;
			mutexUnlock(&start_lock);
		}
		padUpdate(pad);
		if (!appletMainLoop()) {   /* as in start_screen_ask() */
			update_cancel();
			leave();
		}
		if (start_screen_pressed(pad)) {
			update_cancel();
			update_status(&s);
			*why = NULL;
			return s.state == UPDATE_INSTALLED;
		}
		svcSleepThread(16666666ULL);
	}
	update_cancel();   /* its thread has ended */
	*why = s.error;
	return s.state == UPDATE_INSTALLED;
}

/* What there is to say about updates before Linux starts, whose image one
 * replaces. */
static void ask_about_updates(PadState *pad)
{
	char version[16], text[400];
	const char *why;
	int installed;

	switch (update_begin(version)) {
	case UPDATE_DID_NOT_START:
		if (start_screen_ask(pad, "Stremio closed soon after the update\n\nTry version " GX_VERSION
				     " again, or go back to the version you had before.",
				     OVERLAY_START_WAITS, "A Try again\nB Go back") != 'B')
			break;
		if (update_go_back())
			start_again(pad, "The version before is back");
		say_and_wait(pad, "The version before cannot be put back\n\nThe file log.txt in /switch/nx2-stremio says why.");
		close_program();
	case UPDATE_OFFERED:
		snprintf(text, sizeof(text), "Version %s is available\n\nYou have " GX_VERSION
			 ". The update takes a minute or two, and you stay signed in.", version);
		if (start_screen_ask(pad, text, OVERLAY_START_WAITS, "A Update\nB Not now") != 'A') {
			update_later();
			break;
		}
		while (!(installed = install_update(pad, &why)) && why &&
		       start_screen_ask(pad, why, OVERLAY_START_WAITS, "A Try again\nB Not now") == 'A')
			;
		if (!installed)
			break;
		start_again(pad, "The update is installed");
	}
	start_screen_set("Starting", OVERLAY_START_WORKS, NULL);
}

/* Linux and the programs on it are spread over more addresses than a process
 * of 36 bits (64 GB) has. The homebrew menu, and what is started from it, has
 * as many as the game it was opened with: 39 bits (512 GB) from a Switch 2
 * game. Says so and waits for + if these are too few; returns whether they
 * are enough. */
static int enough_addresses(PadState *pad)
{
	u64 size = 0;

	svcGetInfo(&size, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0);
	if (size >= (256ULL << 30))
		return 1;
	say_and_wait(pad, "Stremio cannot run from here\n\nHold R while you open a Switch 2 game, then start Stremio from the "
		     "homebrew menu.");
	return 0;
}

/* A file that Stremio needs next to the program. */
static int is_there(const char *name, PadState *pad)
{
	char path[512], text[400];
	struct stat st;

	snprintf(path, sizeof(path), GX_DIR "/%s", name);
	if (!stat(path, &st))
		return 1;
	host_log("gx: %s: %s\n", path, strerror(errno));
	snprintf(text, sizeof(text), "A file is missing on the SD card\n\n"
		 "Copy it from the download to\n/switch/nx2-stremio/%s", name);
	say_and_wait(pad, text);
	return 0;
}

extern const unsigned char empty_disk[], empty_disk_end[];   /* data.S */

/* The app's data, NAME next to the program: an empty disk at the first start,
 * which is in place only once it is whole. It is not in the download, where a
 * copy of the folder for an update would take the place of the one in use. */
static int have_data(const char *name, PadState *pad)
{
	char path[512], new[520];
	struct stat st;
	z_stream z = { .next_in = (Bytef *)empty_disk, .avail_in = empty_disk_end - empty_disk };
	size_t size = 1 << 20;
	unsigned char *piece;
	int state, written = 1;
	FILE *f;

	snprintf(path, sizeof(path), GX_DIR "/%s", name);
	if (!stat(path, &st))
		return 1;
	host_log("gx: %s is made\n", path);
	snprintf(new, sizeof(new), "%s.new", path);
	piece = malloc(size);
	f = fopen(new, "wb");
	state = piece && f ? inflateInit2(&z, MAX_WBITS + 16) : Z_MEM_ERROR;   /* a gzip file */
	while (state == Z_OK && written) {
		z.next_out = piece;
		z.avail_out = size;
		state = inflate(&z, Z_NO_FLUSH);
		written = fwrite(piece, 1, size - z.avail_out, f) == size - z.avail_out;
	}
	inflateEnd(&z);
	free(piece);
	if (f && fclose(f))
		written = 0;
	if (state == Z_STREAM_END && written && !rename(new, path))
		return 1;
	host_log("gx: %s: %d, %s\n", new, state, strerror(errno));
	remove(new);
	say_and_wait(pad, "The SD card cannot be written to\n\nStremio keeps its data there. It needs 400 MB of free space.");
	return 0;
}

int main(int argc, char **argv)
{
	static Thread display_thread, watchdog_thread, probe_thread;
	u64 begun = host_now_ns(), opened;
	PadState pad;
	int choice = 0;
	Result r = 0;
#ifdef __SWITCH2__
	int to_menu;
#endif

	cores_init();
#ifdef __SWITCH2__
	/* Before any thread: their stacks go anywhere in the stack region. */
	images_reserve();
	svcGetThreadPriority(&main_priority, CUR_THREAD_HANDLE);
	svcGetThreadCoreMask(&main_core, &main_cores, CUR_THREAD_HANDLE);
#endif
	/* Any number of players, so that Joy-Con taken off, put back or paired
	 * while we run are let in (with one, only the HOME menu takes them);
	 * all of them read as one pad. */
	padConfigureInput(8, HidNpadStyleSet_NpadStandard);
	padInitializeAny(&pad);
	mkdir(GX_DIR, 0777);
	read_commands();
	/* A menu only when there is something to choose, or when L is held. */
	padUpdate(&pad);
	if (command_count > 1 || (padGetButtons(&pad) & HidNpadButton_L)) {
		console_back();
		choice = menu(&pad);
		if (choice < 0)
			close_program();
		consoleClear();
	}
	/* Before all that takes time: the screen is black until then. */
	if (strstr(commands[choice], "-w "))
		r = start_screen_open();
	else
		console_back();
	opened = host_now_ns();
	if (R_SUCCEEDED(threadCreate(&display_thread, display, NULL, NULL, 0x8000, 0x2C, -2))) {
		free_cores(display_thread.handle);
		know_thread(display_thread.handle, "display");
		threadStart(&display_thread);
	}
	if (!enough_addresses(&pad))
		close_program();
	log_file = fopen(GX_DIR "/log.txt", "w");
	if (log_file) {
		static Thread writer;

		setvbuf(log_file, NULL, _IOFBF, 64 << 10);
		if (R_SUCCEEDED(threadCreate(&writer, log_writer, NULL, NULL, 0x8000, 0x2C, -2))) {
			free_cores(writer.handle);
			know_thread(writer.handle, "log");
			threadStart(&writer);
		} else {
			host_log("gx: no thread for the log: it is written once it is full or synced\n");
		}
	}
	booster_start();   /* its thread logs: once there is a log */
	host_log("gx: the screen was open %lu ms after the program began (%#x)\n", (opened - begun) / 1000000, r);
	host_log("gx: %d cores (mask %#lx)\n", core_count, (unsigned long)cores);
#ifdef __SWITCH2__
	/* What the GL driver (OunceVK, Mesa) says goes to stderr: into the log,
	 * with its EGL messages in full, while EGL on the Switch 2 is new. */
	{
		static const devoptab_t dotab_log = { .name = "log", .write_r = stderr_to_log };

		devoptab_list[STD_ERR] = &dotab_log;
		setenv("EGL_LOG_LEVEL", "debug", 1);
		/* NVK's own errors, with the stage the GPU failed to open at. */
		setenv("NVK_DEBUG", "errors", 1);
	}
#endif

	if (commands[choice][0] == '[' && strchr(commands[choice], ']'))
		memmove(commands[choice], strchr(commands[choice], ']') + 1,
			strlen(strchr(commands[choice], ']')));
	game_bindings_parse(NULL);
	/* The options, before the program (launch.txt, from the launcher):
	 *   -w / -b       a Wayland display / the browser's debugging pipe
	 *   @img / =img   the root image / the profile image, next to the NRO
	 *   -c<n>         processors the guest is told about
	 *   -T            YouTube's TV page, full screen
	 *   -F / -R       start full screen / in portrait (My sites)
	 *   -M<n>         the pad's mode: 0 browser, 1 keyboard and mouse, 2 controller
	 *   -K<k>,...     the keyboard and mouse keys, in keys.h's order
	 *   -N<url>       a page to go to once open (chrome:// ones)
	 *   -A<l>,<t>,<r>,<b>  where the address bar is
	 *   -l            720p on a TV too
	 *   -p            diagnostics in the log; -t traces every syscall
	 *   -x<letters>   experiments (b, h, p, d: see below) */
	for (char *word = strtok(commands[choice], " "); word && guest_argc < MAX_ARGS;
	     word = strtok(NULL, " ")) {
		/* Before the program: -t, -b, @<root image>, ><guest file to copy out>. */
		if (!guest_argc && !strcmp(word, "-t"))
			gx_trace = 1;
		else if (!guest_argc && !strcmp(word, "-b"))
			browser = 1;
		else if (!guest_argc && !strcmp(word, "-w"))
			wayland = 1;
		else if (!guest_argc && !strcmp(word, "-T"))
			tv_mode = 1;
		else if (!guest_argc && !strcmp(word, "-l"))
			stay_720p = 1;   /* not 1080p on a TV: faster */
		else if (!guest_argc && !strcmp(word, "-F"))
			start_full_screen = 1;   /* a site of the launcher's, full screen */
		else if (!guest_argc && !strncmp(word, "-M", 2))
			overlay_set_mode(atoi(word + 2));   /* the pad's mode from the start */
		else if (!guest_argc && !strcmp(word, "-R"))
			wl_set_portrait(1);   /* a site of the launcher's, in portrait */
		else if (!guest_argc && !strncmp(word, "-N", 2))
			cdp_start_url(word + 2);   /* a page Chromium will not open from its command line */
		else if (!guest_argc && !strncmp(word, "-K", 2))
			game_bindings_parse(word + 2);   /* the keyboard and mouse mode's keys */
		else if (!guest_argc && !strcmp(word, "-p"))
			profiling = cdp_network_log = 1;
		else if (!guest_argc && !strncmp(word, "-x", 2)) {
			experiment = word + 2;
			no_kernel_prio = !!strchr(experiment, 'b');
			gx_no_priorities = !!strchr(experiment, 'p');
			lkl_blk_sync = !!strchr(experiment, 'd');
		}
		else if (!guest_argc && !strncmp(word, "-A", 2)) {
			int l, t, r, b;   /* -A<left>,<top>,<right>,<bottom>: the address bar */

			if (sscanf(word + 2, "%d,%d,%d,%d", &l, &t, &r, &b) == 4)
				wl_address_bar(l, t, r, b);
		}
		else if (!guest_argc && !strncmp(word, "-c", 2) && word[2]) {
			cpu_count = atoi(word + 2);
#ifdef __SWITCH2__
			/* -c3 is the Switch 1's three cores: as many as there are. */
			if (cpu_count == 3 && core_count > 3)
				cpu_count = core_count;
#endif
		}
		else if (!guest_argc && word[0] == '@')
			root_image_name = word + 1;
		else if (!guest_argc && word[0] == '=')
			profile_name = word + 1;
		else if (!guest_argc && word[0] == '>')
			export_path = word + 1;
		else
			guest_argv[guest_argc++] = word;
	}
	if (wayland)
		ask_about_updates(&pad);
	if ((root_image_name && !is_there(root_image_name, &pad)) || (profile_name && !have_data(profile_name, &pad)))
		close_program();
	if (!guest_argc)
		guest_argv[guest_argc++] = "/bin/hello";
	/* The console's theme, which Chromium has no way to ask about here (it
	 * asks GTK or the desktop over D-Bus): dark, its windows and the pages'
	 * prefers-color-scheme are dark too, as its "Device" setting means. */
	if (browser && guest_argc < MAX_ARGS) {
		ColorSetId theme = ColorSetId_Light;

		if (R_SUCCEEDED(setsysInitialize())) {
			setsysGetColorSetId(&theme);
			setsysExit();
		}
		if (theme == ColorSetId_Dark)
			guest_argv[guest_argc++] = "--force-dark-mode";
	}
	/* On a TV (the console in its dock), 1080p: the screen is made
	 * 1920 x 1080 (gl_screen()) and Chromium is told to draw at one and a
	 * half times (wl.c, wp_fractional_scale_v1), so that pages are laid out
	 * as on the console's own screen, only sharper. It follows the console
	 * in and out of the dock (tv_screen()). */
	if (wayland && !stay_720p)
		tv_screen();
	if (start_full_screen && !tv_mode && guest_argc < MAX_ARGS)
		guest_argv[guest_argc++] = "--start-fullscreen";
	if (tv_mode && browser && guest_argc + 2 <= MAX_ARGS) {
		static char features[1024];

		/* Nor does it say what Chromium it is in other headers (client
		 * hints). Chromium takes only the last --disable-features. */
		for (int i = 1; i < guest_argc; i++)
			if (!strncmp(guest_argv[i], "--disable-features=", 19)) {
				snprintf(features, sizeof(features), "%s,UserAgentClientHint", guest_argv[i]);
				guest_argv[i] = features;
			}
		guest_argv[guest_argc++] = "--user-agent=" TV_USER_AGENT;
		/* Full screen without the bubble that says how to leave it: since
		 * Chromium 151 a full screen whose bubble is not seen presented
		 * within 1.5 s is undone, and on the Switch 2 (and on the PC) it is
		 * not seen. There is nothing to leave it for here. */
		guest_argv[guest_argc++] = "--kiosk";
		wl_address_bar(0, 0, 0, 0);   /* none on the screen */
	}

	/* Everything runs on created threads: on the main thread of a homebrew,
	 * threadGetSelf() is not what LKL needs it to be (see nro/source/main.c). */
	free_cores(CUR_THREAD_HANDLE);
	know_thread(envGetMainThreadHandle(), "main");
	/* These two at the guest's priority, the lowest: what they do every ten
	 * seconds (asking the kernel about every block of memory, writing the
	 * log to the card) took the processor from the guest's threads for as
	 * long, and a video being played stopped for a moment each time. */
	if (R_SUCCEEDED(threadCreate(&watchdog_thread, watchdog, NULL, NULL, 0x10000, GUEST_PRIO, -2))) {
		free_cores(watchdog_thread.handle);
		know_thread(watchdog_thread.handle, "watchdog");
		threadStart(&watchdog_thread);
	}
	if (R_SUCCEEDED(threadCreate(&probe_thread, kernel_probe, NULL, NULL, 0x10000, GUEST_PRIO, -2))) {
		free_cores(probe_thread.handle);
		know_thread(probe_thread.handle, "probe");
		threadStart(&probe_thread);
	}
#ifdef __SWITCH2__
	{
		static Thread beacon_thread;

		/* Above the guest's threads, to be heard when they are busy. Only
		 * with GX_BEACON in the environment of gx: it is slow. */
		if (getenv("GX_BEACON") &&
		    R_SUCCEEDED(threadCreate(&beacon_thread, beacon, NULL, NULL, 0x10000, 0x2C, -2))) {
			free_cores(beacon_thread.handle);
			know_thread(beacon_thread.handle, "beacon");
			threadStart(&beacon_thread);
		}
	}
#endif
	if (profiling) {
		static Thread profiler_thread;

		/* Above the guest, to catch it where it is. */
		if (R_SUCCEEDED(threadCreate(&profiler_thread, profiler, NULL, NULL, 0x10000, 0x2C, -2))) {
			free_cores(profiler_thread.handle);
			know_thread(profiler_thread.handle, "profiler");
			threadStart(&profiler_thread);
		}
	}
	if (start_thread(run, NULL, MAIN_STACK)) {
		host_log("gx: cannot start\n");
		crashed = 1;
	}

	while (appletMainLoop()) {
		padUpdate(&pad);
		if (wayland && !stay_720p)
			tv_screen();
		start_screen_pressed(&pad);   /* gx_start_ask() waits for it */
		/* With a window, + opens the overlay and Quit is in it. */
		if (!wayland && (padGetButtonsDown(&pad) & HidNpadButton_Plus))
			break;
		if (__atomic_load_n(&quit_wanted, __ATOMIC_SEQ_CST))
			break;
		if (crashed) {
			svcSleepThread(1000000000ULL);   /* what the others have to say */
			say_crashed();
			/* Straight out: the way below asks the browser to close
			 * and waits on locks the dead thread may hold. The log
			 * was written when it died. */
			leave();
		}
		svcSleepThread(16666666ULL);
	}
#ifdef __SWITCH2__
	/* Not when the HOME menu closes us: it waits for the process to end. */
	to_menu = __atomic_load_n(&quit_wanted, __ATOMIC_SEQ_CST);
#endif
	/* A browser first: asked to close, it writes what it was keeping in
	 * memory (cookies among it) and ends by itself. */
	if (wayland) {
		wl_close();
		for (int i = 0; i < 1000 && !finished && !wl_closed(); i++)
			svcSleepThread(10000000ULL);
		svcSleepThread(300000000ULL);
	}
	leaving = 1;
	for (int i = 0; i < 500 && profile_mounted && !left; i++)
		svcSleepThread(10000000ULL);   /* five seconds at most: the kernel may be stuck */
	if (serviceIsActive(&profile_image.s)) {
		fsFileFlush(&profile_image);
		fsFileClose(&profile_image);
	}
	int locked = 0;
	for (int i = 0; i < 100 && !(locked = mutexTryLock(&print_lock)); i++)
		svcSleepThread(10000000ULL);
	if (locked)
		mutexUnlock(&print_lock);
	else
		mutexInit(&print_lock);   /* its holder is stuck */
	sync_log();
	/* Back to the launcher: the program started again, as its title does
	 * it (no --browser, no launch.txt: the launcher). Only a title can; from
	 * the album, Quit. Not on the Switch 2, where the title is the game the
	 * Homebrew loader was started from (kaiHEN): the game would start. */
#ifdef __SWITCH2__
	to_launcher = 0;
	if (to_menu)
		hand_back();
#endif
	if (to_launcher && (appletGetAppletType() == AppletType_Application ||
			    appletGetAppletType() == AppletType_SystemApplication) &&
	    R_SUCCEEDED(appletRestartProgram(NULL, 0)))
		svcSleepThread(5000000000ULL);   /* the system ends this process meanwhile */
	leave();
	return 0;
}
