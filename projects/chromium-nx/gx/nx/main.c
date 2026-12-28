/*
 * main.c - the program on the console (Horizon, libnx): what it runs, the kernel's
 * start, and the way there. The other files of this folder are the rest of what
 * gx asks of its host (gx.h), host_*, and what they share, nx_* (nx.h).
 *
 * On the SD card, in /switch/nx2-stremio:
 *   nx2-stremio.img       the root: everything that the guest runs
 *   stremio-data.ext4     its /root, which lasts
 *   log.txt               everything gx and the guest print
 *   programs.txt          other command lines, one a line, for the debug menu,
 *                         under the name in brackets if one starts with it.
 *                         What can come before the program: see main()
 */
#include <stdlib.h>
#include <string.h>
#include <sys/iosupport.h>
#include <sys/stat.h>
#include <time.h>
#include "nx.h"
#include "gxhost.h"
#include "picture.h"
#include "sound.h"
#include "version.h"
#include "video.h"
#include "wl.h"

/* What runs when there is no programs.txt: the official Stremio TV app in the
 * Android Translation Layer. Both, and Android's core library, were compiled
 * ahead of time (oat/ next to them), since a program here has no memory it can
 * write code to and then run.
 * HeapMaxFree, as on Android devices: with the runtime's 2 MB it collects
 * garbage twice as often. */
#define DEFAULT_COMMAND \
	"=stremio-data.ext4 /usr/bin/stremio-start " \
	"/usr/bin/android-translation-layer /root/stremio/stremio-tv.apk -X -Xmx" STR(JAVA_HEAP_MB) "m -X -Xusejit:false " \
	"-X -Xnoimage-dex2oat -X -XX:DisableHSpaceCompactForOOM -X -XX:HeapMaxFree=8m -w " STR(WL_SCREEN_WIDTH) " -h " STR(WL_SCREEN_HEIGHT)

/* The kernel's memory holds every file that is not on an image (/tmp, shared
 * memory files) and its network buffers; the page cache is dropped when little
 * is free (gsys.c). Of 256 MB 130 stayed free and 40 to 60 could not be
 * dropped: 192, and the guest has the difference.
 *
 * nohz=off: the kernel's tick keeps going when it has nothing to do. Without
 * it, each time it went idle and back (several times a syscall when threads
 * take turns) it stopped and restarted its tick, each a wake of the host
 * thread that is its timer: two threads making syscalls at once paid 55 us a
 * call and 35 with it, and an animation went from 27 to 38
 * pictures a second. */
#define KERNEL_MEM_MB 192
#define KERNEL_ARGS "mem=" STR(KERNEL_MEM_MB) "M loglevel=4 nohz=off"
const size_t nx_kernel_mem = (size_t)KERNEL_MEM_MB << 20;

/* Host functions called for the guest (the GL driver) run on these too. On
 * the Switch 2 the driver is Zink over NVK, whose shader compiler (NIR, NAK)
 * wants more than Mesa for the Switch did, and an overflow there is a fault,
 * which ends the process without a word. Not more: the stacks
 * are in the stack region, of which the images take most (host_reserve()). */
#define MAIN_STACK (4UL << 20)

void host_random(void *buf, size_t len) { randomGet(buf, len); }

uint64_t host_now_ns(void) { return armTicksToNs(armGetSystemTick()); }

uint64_t host_hwcap(int which)
{
	return which ? 0 : GX_HWCAP_A78C;
}

void *host_symbol(const char *name)
{
	if (!strcmp(name, "gx_start_say"))
		return gx_start_say;
	if (!strcmp(name, "gx_start_ask"))
		return gx_start_ask;
	if (!strcmp(name, "gx_card_app"))
		return gx_card_app;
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
	if (!strncmp(name, "gx_video_", 9))
		return video_symbol(name);
	if (!strncmp(name, "gx_picture_", 11))
		return picture_symbol(name);
	return NULL;
}

#define MAX_COMMANDS 24
#define MAX_ARGS 64

static char commands[MAX_COMMANDS][4096];
const char *nx_root_image_name = "nx2-stremio.img";   /* or @<image>: a squashfs image next to the program */
static const char *profile_name;      /* =<image>: one that is the guest's /root, and written */
static int command_count;
static char *guest_argv[MAX_ARGS + 1];
static int guest_argc;

static void read_commands(void)
{
	FILE *f = fopen(GX_DIR "/programs.txt", "r");
	char line[4096];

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

/* The system's error dialog, over the app's last picture. */
static void say_crashed(void)
{
	ErrorApplicationConfig c;
	int damaged = nx_profile_damaged();

	if (R_FAILED(errorApplicationCreate(&c,
			damaged ? "Stremio's saved data is damaged."
			: nx_ran_out ? "Stremio ran out of memory and has to close."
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
	host_log("gx: starting the kernel (" KERNEL_ARGS ")\n");
	/* Where LKL's virtio devices tell the kernel they exist. */
	lkl_host_ops.virtio_devices = lkl_virtio_devs;
	ret = lkl_init(&lkl_host_ops);
	if (!ret)
		net_id = nx_net_add();
	if (!ret) {
		char path[512];

		snprintf(path, sizeof(path), GX_DIR "/%s", nx_root_image_name);
		if (nx_image_open(&nx_root_image, path, FsOpenMode_Read))
			disk_id = lkl_disk_add(&nx_root_disk);
		if (disk_id < 0) {
			host_log("gx: cannot use %s as a disk (%d)\n", path, disk_id);
			host_exit(1);
		}
	}
	if (!ret && profile_name && disk_id >= 0) {
		snprintf(nx_old_profile_path, sizeof(nx_old_profile_path), GX_DIR "/%s", profile_name);
		if (nx_image_open(&nx_profile_image, nx_old_profile_path, FsOpenMode_Read | FsOpenMode_Write | FsOpenMode_Append)) {
			s64 size = 0;
			Result rc;

			if (nx_profile_damaged())
				host_log("gx: %s is damaged: replace it\n", nx_old_profile_path);
			rc = fsFileGetSize(&nx_profile_image, &size);
			if (R_SUCCEEDED(rc) && size < PROFILE_SIZE)
				rc = fsFileSetSize(&nx_profile_image, PROFILE_SIZE);
			if (R_FAILED(rc))
				host_log("gx: %s cannot be made larger (%#x)\n", nx_old_profile_path, rc);
			profile_id = lkl_disk_add(&nx_profile_disk);
		}
		if (profile_id < 0)
			host_log("gx: cannot use %s as a disk: nothing will be kept\n", nx_old_profile_path);
	}
	if (!ret)
		ret = lkl_start_kernel(KERNEL_ARGS);
	if (ret) {
		host_log("gx: the kernel did not start (%d)\n", ret);
		host_exit(1);
	}
	nx_kernel_running = 1;
	/* The kernel has no clock to read the date from and starts in 1970. */
	lkl_syscall(__lkl__NR_clock_settime, params);
	if (net_id >= 0)
		nx_net_up(net_id);

	nx_mount_root(disk_id, profile_id);
	nx_populate_root();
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
	gx_set_cpus(nx_core_count);
	if (nx_profiling)
		nx_bench_syscalls();
	/* Descriptors 0-2 are the console; keep the kernel from handing those
	 * numbers out. */
	for (int i = 0; i < 3; i++)
		lkl_sys_open("/tmp/.stdio", LKL_O_RDWR | LKL_O_CREAT, 0644);

	if (gmem_init() || gmem_low_init()) {
		host_log("gx: cannot set up the guest address space\n");
		host_exit(1);
	}
	if (wl_start())
		host_log("gx: cannot open the Wayland display\n");
	host_log("gx: running %s\n\n", guest_argv[0]);
	gx_exec(guest_argv[0], guest_argc, guest_argv, guest_env);
	host_exit(1);
}

/* Asks the kernel how its memory is, when the watchdog says so: on a thread
 * of its own, since a kernel that has stopped never answers and whoever asks
 * waits with it. */
volatile int nx_kernel_asked;
static volatile int leaving, left;

static void kernel_probe(void *arg)
{
	for (;;) {
		if (nx_kernel_asked) {
			if (nx_kernel_running)
				gx_check_kernel_memory(nx_profiling);
			nx_kernel_asked = 0;
		}
		if (leaving && !left) {
			/* The user quits: what the kernel still has in memory of
			 * the profile goes to its image first. Asked here because
			 * the main thread cannot ask the kernel anything. */
			long none[6] = { 0 };

			if (nx_profile_mounted && nx_kernel_running)
				lkl_syscall(__lkl__NR_sync, none);
			left = 1;
		}
		svcSleepThread(100000000ULL);
	}
}

int main(int argc, char **argv)
{
	static Thread display_thread, watchdog_thread, probe_thread;
	u64 begun = host_now_ns(), opened;
	PadState pad;
	int choice = 0;
	Result r = 0;
	int to_menu;

	nx_cores_init();
	/* Before any thread: their stacks go anywhere in the stack region. */
	nx_images_reserve();
	svcGetThreadPriority(&nx_main_priority, CUR_THREAD_HANDLE);
	svcGetThreadCoreMask(&nx_main_core, &nx_main_cores, CUR_THREAD_HANDLE);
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
		nx_console_back();
		choice = menu(&pad);
		if (choice < 0)
			nx_close_program();
		consoleClear();
	}
	/* Before all that takes time: the screen is black until then. */
	r = nx_start_screen_open();
	opened = host_now_ns();
	if (R_SUCCEEDED(threadCreate(&display_thread, nx_display, NULL, NULL, 0x8000, 0x2C, -2))) {
		nx_free_cores(display_thread.handle);
		nx_know_thread(display_thread.handle, "display");
		threadStart(&display_thread);
	}
	if (!nx_enough_addresses(&pad))
		nx_close_program();
	nx_log_file = fopen(GX_DIR "/log.txt", "w");
	if (nx_log_file) {
		static Thread writer;

		setvbuf(nx_log_file, NULL, _IOFBF, 64 << 10);
		if (R_SUCCEEDED(threadCreate(&writer, nx_log_writer, NULL, NULL, 0x8000, 0x2C, -2))) {
			nx_free_cores(writer.handle);
			nx_know_thread(writer.handle, "log");
			threadStart(&writer);
		} else {
			host_log("gx: no thread for the log: it is written once it is full or synced\n");
		}
	}
	nx_booster_start();   /* its thread logs: once there is a log */
	host_log("gx: the screen was open %lu ms after the program began (%#x)\n", (opened - begun) / 1000000, r);
	host_log("gx: %d cores (mask %#lx)\n", nx_core_count, (unsigned long)nx_cores);
	/* What the GL driver (OunceVK, Mesa) says goes to stderr: into the log,
	 * with its EGL messages in full, while EGL on the Switch 2 is new. */
	{
		static const devoptab_t dotab_log = { .name = "log", .write_r = nx_stderr_to_log };

		devoptab_list[STD_ERR] = &dotab_log;
		setenv("EGL_LOG_LEVEL", "debug", 1);
		/* NVK's own errors, with the stage the GPU failed to open at. */
		setenv("NVK_DEBUG", "errors", 1);
	}

	if (commands[choice][0] == '[' && strchr(commands[choice], ']'))
		memmove(commands[choice], strchr(commands[choice], ']') + 1,
			strlen(strchr(commands[choice], ']')));
	/* The options, before the program:
	 *   @img / =img   the root image / the data image, next to the NRO
	 *   -p            diagnostics in the log; -t traces every syscall
	 *   ><file>       a guest file to copy out at the end */
	for (char *word = strtok(commands[choice], " "); word && guest_argc < MAX_ARGS;
	     word = strtok(NULL, " ")) {
		if (!guest_argc && !strcmp(word, "-t"))
			gx_trace = 1;
		else if (!guest_argc && !strcmp(word, "-p"))
			nx_profiling = 1;
		else if (!guest_argc && word[0] == '@')
			nx_root_image_name = word + 1;
		else if (!guest_argc && word[0] == '=')
			profile_name = word + 1;
		else if (!guest_argc && word[0] == '>')
			nx_export_path = word + 1;
		else if (!guest_argc && word[0] == '-')
			host_log("gx: there is no option %s any more\n", word);
		else
			guest_argv[guest_argc++] = word;
	}
	if (!guest_argc) {
		host_log("gx: no program in the command\n");
		nx_close_program();
	}
	nx_ask_about_updates(&pad);
	if (!nx_is_there(nx_root_image_name, &pad) || (profile_name && !nx_have_data(profile_name, &pad)))
		nx_close_program();
	/* Everything runs on created threads: on the main thread of a homebrew,
	 * threadGetSelf() is not what LKL needs it to be. */
	nx_free_cores(CUR_THREAD_HANDLE);
	nx_know_thread(envGetMainThreadHandle(), "main");
	/* These two at the guest's priority, the lowest: what they do every ten
	 * seconds (asking the kernel about every block of memory, writing the
	 * log to the card) took the processor from the guest's threads for as
	 * long, and a video being played stopped for a moment each time. */
	if (R_SUCCEEDED(threadCreate(&watchdog_thread, nx_watchdog, NULL, NULL, 0x10000, GUEST_PRIO, -2))) {
		nx_free_cores(watchdog_thread.handle);
		nx_know_thread(watchdog_thread.handle, "watchdog");
		threadStart(&watchdog_thread);
	}
	if (R_SUCCEEDED(threadCreate(&probe_thread, kernel_probe, NULL, NULL, 0x10000, GUEST_PRIO, -2))) {
		nx_free_cores(probe_thread.handle);
		nx_know_thread(probe_thread.handle, "probe");
		threadStart(&probe_thread);
	}
	if (nx_profiling) {
		static Thread profiler_thread;

		/* Above the guest, to catch it where it is. */
		if (R_SUCCEEDED(threadCreate(&profiler_thread, nx_profiler, NULL, NULL, 0x10000, 0x2C, -2))) {
			nx_free_cores(profiler_thread.handle);
			nx_know_thread(profiler_thread.handle, "profiler");
			threadStart(&profiler_thread);
		}
	}
	if (nx_thread_start(run, NULL, MAIN_STACK)) {
		host_log("gx: cannot start\n");
		nx_crashed = 1;
	}

	while (appletMainLoop()) {
		padUpdate(&pad);
		nx_start_screen_pressed(&pad);   /* gx_start_ask() waits for it */
		if (__atomic_load_n(&nx_quit_wanted, __ATOMIC_SEQ_CST))
			break;
		if (nx_crashed) {
			svcSleepThread(1000000000ULL);   /* what the others have to say */
			say_crashed();
			/* Straight out: the way below asks the program to close
			 * and waits on locks the dead thread may hold. The log
			 * was written when it died. */
			nx_leave();
		}
		svcSleepThread(16666666ULL);
	}
	/* Not when the HOME menu closes us: it waits for the process to end. */
	to_menu = __atomic_load_n(&nx_quit_wanted, __ATOMIC_SEQ_CST);
	/* The program first: asked to close, it writes what it was keeping in
	 * memory and ends by itself. */
	wl_close();
	for (int i = 0; i < 1000 && !nx_finished && !wl_closed(); i++)
		svcSleepThread(10000000ULL);
	svcSleepThread(300000000ULL);
	leaving = 1;
	for (int i = 0; i < 500 && nx_profile_mounted && !left; i++)
		svcSleepThread(10000000ULL);   /* five seconds at most: the kernel may be stuck */
	if (serviceIsActive(&nx_profile_image.s)) {
		fsFileFlush(&nx_profile_image);
		fsFileClose(&nx_profile_image);
	}
	int locked = 0;
	for (int i = 0; i < 100 && !(locked = mutexTryLock(&nx_print_lock)); i++)
		svcSleepThread(10000000ULL);
	if (locked)
		mutexUnlock(&nx_print_lock);
	else
		mutexInit(&nx_print_lock);   /* its holder is stuck */
	nx_sync_log();
	if (to_menu)
		nx_hand_back();
	nx_leave();
	return 0;
}
