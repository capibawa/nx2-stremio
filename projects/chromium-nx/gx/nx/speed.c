/* Changed in December 2026 to run Stremio on the Switch 2. */
/* speed.c - the processor's speed. */
#include <malloc.h>
#include <string.h>
#include "nx.h"
#include "picture.h"
#include "video.h"

/*
 * The console's processor goes faster in its boost mode (the system's "fast
 * load"), which throttles the GPU meanwhile: while the program starts
 * (STARTUP_BOOST_NS at most), while a button is held and for a while after it,
 * and while it has a video of 4K to decode, which is mostly work for the
 * processor, and not otherwise.
 */
#define STARTUP_BOOST_NS 40000000000ULL
#define VIDEO_BOOST_NS 2000000000ULL

volatile u64 nx_button_until;
static volatile u64 startup_until;   /* host_now_ns() */

/* The boost as it should be now: from nx_tick(), without a thread of its
 * own (the process's threads run out, see nx_log_tick()). */
static void boost_tick(void)
{
	static int boosted, broken;
	u64 now = host_now_ns();
	int want = now < startup_until || now < nx_button_until ||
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
unsigned nx_processor_mhz(void)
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
 * system's own work, and whose threads that was. A core tells its idle time only
 * to a thread on it, and the guest's threads would not make room there for one
 * of their priority. */
void nx_say_load(void)
{
	extern char *fake_heap_start, *fake_heap_end;
	static u64 idle_before[64], asked[64], counted_at;
	struct thread_use use = nx_count_thread_use();
	u64 counted = host_now_ns(), since = counted - counted_at;
	char busy[200] = "";
	s32 preferred;
	u64 allowed;

	svcGetThreadCoreMask(&preferred, &allowed, CUR_THREAD_HANDLE);
	svcSetThreadPriority(CUR_THREAD_HANDLE, GUEST_PRIO - 1);
	for (int i = 0; i < nx_core_count; i++) {
		int core = nx_core_list[i];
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
	if (counted_at && use.libraries + use.ours + use.app)   /* else the system does not say */
		snprintf(busy + strlen(busy), sizeof(busy) - strlen(busy), ", by the libraries %d%%, by gx %d%%, by the app %d%%",
			 (int)(use.libraries * 100 / since), (int)(use.ours * 100 / since), (int)(use.app * 100 / since));
	counted_at = counted;
	host_log("gx: processor: %u MHz, cores busy:%s; free: %lu MB for the app, %lu MB for the rest\n", nx_processor_mhz(), busy,
		 (unsigned long)(nx_pool_free * GX_PAGE >> 20), (unsigned long)((fake_heap_end - fake_heap_start - mallinfo().uordblks) >> 20));
}

/*
 * While sound is heard or a video moves, the system is told media is playing:
 * it then neither dims the screen nor goes to sleep for want of buttons
 * pressed, as it did in the middle of a video. A quiet scene has no sound to
 * speak of, a page with music no video. Ten seconds of neither and it may.
 */
#define MEDIA_QUIET_NS 10000000000ULL
u64 nx_last_heard;

static void media_tick(void)
{
	static int said = 1;   /* nx_booster_start() */
	u64 heard = __atomic_load_n(&nx_last_heard, __ATOMIC_RELAXED), seen = picture_time();
	u64 last = heard > seen ? heard : seen;
	int playing = last && host_now_ns() < last + MEDIA_QUIET_NS;

	if (playing != said) {
		said = playing;
		appletSetMediaPlaybackState(playing);
		host_log("gx: %s\n", playing ? "media playing, no sleep" : "no media playing, sleep allowed");
	}
}

/* No sleep either until the program has a window and nx_tick() decides: the
 * first start downloads and compiles for minutes without a button pressed. */
void nx_booster_start(void)
{
	startup_until = host_now_ns() + STARTUP_BOOST_NS;
	boost_tick();
	appletSetMediaPlaybackState(true);
}

volatile u32 nx_ticks;

/* What runs now and then without a thread of its own: from host_input(),
 * which the compositor's loop calls every few milliseconds. */
void nx_tick(void)
{
	static u64 last_log, last_boost;
	u64 now = host_now_ns();

	nx_ticks++;
	if (now - last_log > 20000000ULL) {
		last_log = now;
		nx_log_tick();
	}
	if (now - last_boost > 200000000ULL) {
		last_boost = now;
		boost_tick();
		media_tick();
	}
}
