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

extern volatile int nx_kernel_asked;
extern const size_t nx_kernel_mem;
extern const char *nx_root_image_name;

/* ---------- check.c ---------- */

void nx_ask_about_updates(PadState *pad);
int nx_enough_addresses(PadState *pad);
int nx_is_there(const char *name, PadState *pad);
int nx_have_data(const char *name, PadState *pad);

/* ---------- log.c ---------- */

extern FILE *nx_log_file;
extern Mutex nx_log_file_lock;
extern Mutex nx_print_lock;
extern volatile int nx_print_stage;
void nx_log_server_start(void);
void nx_log_tick(void);
void nx_log_writer(void *arg);
ssize_t nx_stderr_to_log(struct _reent *r, void *fd, const char *ptr, size_t len);
void nx_sync_log(void);
int nx_trial_failed(const char *name);
void nx_kernel_print(const char *str, int len);

/* ---------- start.c ---------- */

enum { SCREEN_GIVEN, SCREEN_LOG, SCREEN_START };
extern volatile int nx_console_on;
extern Mutex nx_screen_lock;
extern long nx_start_done;
extern Mutex nx_start_lock;
extern char nx_start_text[400];
Result nx_start_screen_open(void);
void nx_start_screen_set(const char *text, long done, const char *buttons);
char nx_start_screen_pressed(PadState *pad);
void nx_console_off(void);
void nx_console_back(void);
void nx_display(void *arg);
char nx_start_screen_ask(PadState *pad, const char *text, long done, const char *buttons);
void nx_say_and_wait(PadState *pad, const char *text);
NX_NORETURN void nx_close_program(void);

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
};
extern int nx_core_list[64];
extern int nx_core_count;
extern u64 nx_cores;
extern struct known nx_known[MAX_KNOWN];
extern Handle nx_opening_screen;
void nx_cores_init(void);
void nx_bury_threads(void);
int nx_count_threads(void);
int nx_thread_start(void (*fn)(void *), void *arg, size_t stack);
void nx_report_libraries(void);
void nx_in_kernel(int in);
void nx_free_cores(Handle thread);
void nx_know_thread(Handle handle, const char *what);
void nx_kernel_thread(Handle thread, const char *what);

/* ---------- speed.c ---------- */

#define BUTTON_BOOST_NS 10000000000ULL
extern volatile u64 nx_button_until;
extern u64 nx_last_heard;
unsigned nx_processor_mhz(void);
void nx_say_load(void);
void nx_booster_start(void);
void nx_tick(void);

/* ---------- memory.c ---------- */

#define MAX_SHARED_HANDLES 512
struct kernel_use {
	unsigned long blocks, code, shared, heap;
	/* The guest's, by size (up to 16 KB, 256 KB, 2 MB, and above) and by
	 * what may be done with them (nothing, read, write, run). */
	unsigned long sizes[4], perms[4];
};
extern u64 nx_heap_whole;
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
extern const char *nx_export_path;
extern volatile int nx_kernel_running;
extern char nx_old_profile_path[512];
extern struct lkl_disk nx_profile_disk;
extern struct lkl_disk nx_root_disk;
extern FsFile nx_profile_image;
extern FsFile nx_root_image;
extern int nx_profile_mounted;
int nx_image_open(FsFile *image, const char *path, u32 mode);
int nx_profile_damaged(void);
void nx_populate_root(void);
void nx_export_file(void);
void nx_mount_root(int disk_id, int profile_id);

/* ---------- network.c ---------- */

int nx_net_add(void);
void nx_net_up(int id);

/* ---------- sound.c ---------- */

extern Service nx_audio_device;

/* ---------- fault.c ---------- */

void nx_report_address(const char *label, uint64_t addr);

/* ---------- exit.c ---------- */

extern volatile int nx_crashed;
extern volatile int nx_ran_out;
extern volatile int nx_finished;
extern s32 nx_main_core;
extern s32 nx_main_priority;
extern u64 nx_main_cores;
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
