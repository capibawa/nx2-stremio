/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * nx.h - what the console's files share. A name starts with host_ if gx asks it
 * of the console and of the PC alike (gx.h), and with nx_ if it is only here.
 */
#pragma once
#include <stdio.h>
#include <switch.h>
#include <kaihen.h>
#include <lkl.h>
#include <lkl_host.h>
#include "gx.h"

/* Where everything is on the SD card. */
#define GX_DIR "sdmc:/switch/nx2-stremio"
#define STR_(x) #x
#define STR(x) STR_(x)
/* The only priority Horizon time-slices: guest threads may spin. */
#define GUEST_PRIO 0x3B

extern char _start[];   /* the first instruction of the program (libnx's crt0) */

/* ---------- main.c ---------- */

/* The kernel's memory: see KERNEL_ARGS. */
#define KERNEL_MEM_MB 192
extern volatile int nx_kernel_asked;   /* how its memory is */

/* ---------- check.c ---------- */

int nx_open_screen(void);
void nx_ask_about_updates(PadState *pad);
int nx_enough_addresses(void);
int nx_is_there(const char *name, PadState *pad);
int nx_have_data(const char *name, PadState *pad);

/* ---------- log.c ---------- */

extern FILE *nx_log_file;
extern Mutex nx_log_file_lock;
extern Mutex nx_print_lock;
extern volatile int nx_print_stage;
void nx_log_server_start(void);
void nx_log_tick(void);
void nx_log_open(void);
void nx_sync_log(void);
int nx_trial_failed(const char *name);
void nx_kernel_print(const char *str, int len);

/* ---------- start.c ---------- */

enum { SCREEN_GIVEN, SCREEN_LOG, SCREEN_START };
extern volatile int nx_console_on;
extern Mutex nx_screen_lock;
int nx_start_screen_open(void);
void nx_start_screen_set(const char *text, long done, const char *buttons);
void nx_start_screen_progress(const char *text, long done);
char nx_start_screen_pressed(PadState *pad);
int nx_console_off(void);
void nx_console_back(void);
char nx_start_screen_ask(PadState *pad, const char *text, long done, const char *buttons);
void nx_say_and_wait(PadState *pad, const char *text);
NX_NORETURN void nx_close_program(void);

/* ---------- screen.c ---------- */

int nx_screen_open(void);
u64 nx_screen_show_start(const u32 *pixels, int width, int height);

/* ---------- kernel.c ---------- */

/* What the kernel asked for, counted. */
enum {
	KERNEL_SEM_UP, KERNEL_SEM_DOWN, KERNEL_SEM_WAIT, KERNEL_TIMER_SET,
	KERNEL_MUTEX_LOCK, KERNEL_THREAD_CREATE, KERNEL_COUNTS
};
extern unsigned long nx_kernel_counts[KERNEL_COUNTS];

/* ---------- thread.c ---------- */

#define MAX_KNOWN 512
struct known {
	Handle handle;
	const char *what;
	u64 used_ns;                    /* for nx_count_thread_use() */
};
/* Processor time, by whose threads took it: the libraries' (FFmpeg's in a
 * film, and the graphics driver's), our own with the kernel's, the app's. */
struct thread_use {
	u64 libraries, ours, app;
};
extern int nx_core_list[64];
extern int nx_core_count;
extern u64 nx_cores;
extern struct known nx_known[MAX_KNOWN];
extern Handle nx_screen_thread;
void nx_cores_init(void);
void nx_bury_threads(void);
int nx_count_threads(void);
int nx_thread_start(void (*fn)(void *), void *arg, size_t stack);
struct thread_use nx_count_thread_use(void);
void nx_in_kernel(int in);
void nx_free_cores(Handle thread);
void nx_know_thread(Handle handle, const char *what);
void nx_kernel_thread(Handle thread, const char *what);
Result nx_thread_helper(const char *what, void (*run)(void *), size_t stack, int priority);

/* ---------- speed.c ---------- */

#define BUTTON_BOOST_NS 10000000000ULL
extern volatile u64 nx_button_until;
extern u64 nx_last_heard;
unsigned nx_processor_mhz(void);
void nx_say_load(void);
void nx_booster_start(void);
void nx_tick(void);
extern volatile u32 nx_ticks;           /* how often that was */

/* ---------- memory.c ---------- */

#define MAX_SHARED_HANDLES 512
struct kernel_use {
	unsigned long blocks, code, shared, heap;
	/* The guest's, by size (up to 16 KB, 256 KB, 2 MB, and above) and by
	 * what may be done with them (nothing, read, write, run). */
	unsigned long sizes[4], perms[4];
};
extern u64 nx_heap_whole;
/* For the hardware video decoder, which wants so much in one piece for VP9 in 4K
 * and 480 MB for H.264: after two films the heap had only smaller ones. NULL: none. */
#define NX_VIDEO_MEMORY (624UL << 20)
extern void *nx_video_memory;
extern size_t nx_pool_free;
extern size_t nx_pool_pages;
extern Handle nx_shared_handles[MAX_SHARED_HANDLES];
extern u64 nx_threads_free_before;
struct kernel_use nx_count_kernel_use(void);
void nx_images_reserve(void);
Result nx_memory_give_back(void);
u64 nx_heap_in_use(MemoryInfo *info);

/* ---------- disk.c ---------- */

#define PROFILE_SIZE (400L << 20)   /* of stremio-data.ext4 */
extern uint64_t nx_disk_read_bytes;
extern uint64_t nx_disk_read_ns;
extern uint64_t nx_disk_reads;
extern const char *nx_root_name, *nx_profile_name;   /* the images; no profile: NULL */
extern const char *nx_export_path;
extern int nx_profile_mounted;
int nx_profile_damaged(void);
void nx_export_file(void);
void nx_disks_add(void);
void nx_disks_mount(void);
void nx_data_close(void);
void nx_root_close(void);

/* ---------- network.c ---------- */

int nx_net_add(void);
void nx_net_up(int id);

/* ---------- sound.c ---------- */

void nx_sound_close(void);

/* ---------- fault.c ---------- */

void nx_report_address(const char *label, uint64_t addr);

/* ---------- exit.c ---------- */

extern volatile int nx_crashed;
extern volatile int nx_ran_out;
extern volatile int nx_finished;
void nx_main_thread_was(void);   /* called first: how the loader had it */
extern int nx_quit_wanted;
void NX_NORETURN nx_leave(void);
void nx_hand_back(void);
void nx_kernel_panic(void);

/* ---------- report.c ---------- */

extern int nx_profiling;
void nx_bench_syscalls(void);
void nx_report_kernel_use(void);
void nx_report_where(Handle handle, const char *what);
void nx_report_stuck(void);
void nx_profiler(void *arg);
void nx_watchdog(void *arg);
