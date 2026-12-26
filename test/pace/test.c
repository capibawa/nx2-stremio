/*
 * pacetest - pace.c with pretend films and pretend screens.
 *
 * Time is made up, in steps of 20 us. Pictures come as a player gives them,
 * the thread that shows them looks at them as wl.c's does, and the screen
 * takes them at its beats, or whenever there is one (see SLOWEST). Each pair of film and
 * screen has STARTS random starts; counted are the pictures that were on the
 * screen for a time that breaks the rhythm.
 *
 *   ./test            all pairs, as they are now and as they were before pace.c
 *   ./test log        with what pace.c logs
 *   ./test 60         when a picture stays for a sixtieth of a second at least,
 *                     as host_nx.c had it until test 42
 */
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../gxsrc/gx/pace.c"

enum { STARTS = 20, SECONDS = 20 };

static double now = 1e12;
static int verbose;
static double shortest = 1e9 / 120;     /* that a picture is on a screen without beats */

uint64_t host_now_ns(void) { return now; }
struct host_lock *host_lock_new(void) { return (struct host_lock *)1; }
void host_lock_acquire(struct host_lock *l) { (void)l; }
void host_lock_release(struct host_lock *l) { (void)l; }
void host_log(const char *fmt, ...)
{
	va_list ap;

	if (!verbose)
		return;
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
}

static double noise(double most) { return most * rand() / RAND_MAX; }

/* In step with a screen of 60 as the app thinks it is; whenever a loop comes
 * round, about every 10 ms. */
enum player { IN_STEP, LOOP };
/* Nothing; a picture in a hundred is left out, another is 25 ms late, and at
 * times the player's clock jumps; or the speed goes back from 1.5 to 1 half
 * way through; or the player's controls are drawn over it 60 times a second. */
enum trouble { NONE, HICCUPS, SPEED, CONTROLS };

struct result { int odd, pictures; double held; };

/* A screen that takes a picture whenever there is one shows the last again after
 * this long without, and from then on only looks so often, until one is there in
 * time: the Switch 2's own, from what its log says (28 and 56 ms in turn for a
 * film of 24). */
#define SLOWEST (1e9 / 36)

/* One film on one screen; hz 0: a picture whenever there is one. As it was
 * before pace.c if `before`. */
static struct result run(double fps, enum player player, double hz, int before, enum trouble trouble)
{
	double start = now, grid = noise(16.67 * MS), beat = hz ? 1e9 / hz : 0, phase = noise(17 * MS);
	double drift = 0, ideal = start + 500 * MS, extra = 0;
	double due[64], wakes = 0, look = now, last_shown = 0, controls = trouble == CONTROLS ? now : INFINITY;
	double given_at[8], flight[8], shown_at[4000];
	int is_new[8], slow = 0, first = 0, end = 0, k = 0, flights = 0, pictures = 0;
	struct result r = { 0 };

	memset(&film, 0, sizeof(film));
	memset(&screen, 0, sizeof(screen));
	given = shown = 0;
	screen_hz = 0;
	pace_screen(hz ? hz + 0.5 : 120, !hz);
	for (; now < start + SECONDS * 1e9; now += 0.02 * MS) {
		double comes, period = 1e9 / fps;

		if (trouble == SPEED && now < start + SECONDS * 0.5e9)
			period /= 1.5;
		/* The player. */
		if (player == IN_STEP) {
			/* What it takes for the screen's beats moves by half a
			 * millisecond every half second (Choreographer). */
			drift = floor((ideal - start) / 5e8) * 0.5 * MS;
			comes = grid + drift + floor((ideal - grid - drift) / (16.6667 * MS) + 0.5) * 16.6667 * MS;
		} else {
			comes = ceil((ideal - grid) / (10.3 * MS)) * 10.3 * MS + grid;
		}
		if (now >= comes + extra) {
			double came = now + noise(0.6 * MS);

			due[end % 64] = before ? came : pace_picture(came);
			r.held = fmax(r.held, due[end % 64] - came);
			end++;
			k++;
			ideal += period;
			extra = 0;
			if (trouble == HICCUPS) {
				if (k % 100 == 0)
					ideal += period;
				if (k % 100 == 50)
					extra = 25 * MS;
				if (k % 300 == 0)
					ideal += k % 600 ? 30 * MS : -20 * MS;
			}
		}
		/* The screen. */
		while (flights && now >= flight[0]) {
			pace_shown(given_at[0], flight[0] + noise(0.2 * MS));
			last_shown = flight[0];
			if (is_new[0])
				shown_at[pictures++] = flight[0];
			flights--;
			memmove(is_new, is_new + 1, sizeof(is_new) - sizeof(*is_new));
			memmove(flight, flight + 1, sizeof(flight) - sizeof(*flight));
			memmove(given_at, given_at + 1, sizeof(given_at) - sizeof(*given_at));
		}
		/* wl_thread(): it wakes for a picture that is due (before:
		 * within 4 ms), and takes 3 ms to put the screen together. */
		if (now < look)
			continue;
		look = before ? now + 4 * MS : now + 0.02 * MS;
		int fresh = first != end && now >= due[first % 64];

		if (now >= controls) {
			uint64_t next = first != end ? due[first % 64] : UINT64_MAX, again = pictures ? pace_again() : UINT64_MAX;

			/* The window's go to the screen as they come, or with a
			 * picture of the film that is due in a moment. */
			controls += 16.67 * MS + noise(0.02 * MS);
			if (!before && pace_together(next < again ? next : again))
				continue;
		} else {
			if ((!fresh && (before || !pictures || now < pace_again())) || (!before && pace_in_flight()))
				continue;
			if (!wakes)
				wakes = now + noise(0.5 * MS);
			if (now < wakes && !before)
				continue;
		}
		wakes = 0;
		/* picture_take(): with what is due in a moment. */
		while (first < end && due[first % 64] <= now + (before ? 0 : 4 * MS)) {
			first++;                /* only the last one is on the screen */
			fresh = 1;
		}
		pace_taken(fresh);
		pace_given();
		double ready = now + 3 * MS + noise(1 * MS), last = flights ? flight[flights - 1] : last_shown;
		double at = hz ? ceil((ready + 1 * MS - phase) / beat) * beat + phase : fmax(ready, last + shortest);

		if (hz && at <= last + 1)
			at = last + beat;
		if (!hz && last && (slow || at > last + SLOWEST)) {
			slow = at > last + SLOWEST;
			at = last + ceil((at - last) / SLOWEST) * SLOWEST;
		}
		is_new[flights] = fresh;
		given_at[flights] = now;
		flight[flights++] = at;
		look = now + 3 * MS;
	}
	/* From the third second on, or from the second after the change. */
	double from = start + (trouble == SPEED ? SECONDS / 2 + 2 : 3) * 1e9;

	for (int i = 2; i < pictures; i++) {
		double one = shown_at[i] - shown_at[i - 1], two = shown_at[i] - shown_at[i - 2];

		if (shown_at[i - 2] < from)
			continue;
		r.pictures++;
		/* Two together should last two periods, to the nearest beat. */
		r.odd += hz ? fabs(two - 2e9 / fps) > beat * 0.95 : fabs(one - 1e9 / fps) > 2 * MS;
	}
	return r;
}

/* Says and judges STARTS of a pair: `wanted` is how many uneven pictures in a
 * hundred are all right on average. */
static int pair(double fps, enum player player, double hz, enum trouble trouble, double wanted)
{
	static const char *const troubles[] = { "", ", hiccups", ", speed", ", controls" };
	double sum[2] = { 0 }, worst = 0, held = 0;
	int bad;

	for (int start = 0; start < STARTS; start++) {
		srand(start);
		struct result was = run(fps, player, hz, 1, trouble), is = run(fps, player, hz, 0, trouble);

		sum[0] += was.odd * 100. / was.pictures;
		sum[1] += is.odd * 100. / is.pictures;
		worst = fmax(worst, is.odd * 100. / is.pictures);
		held = fmax(held, is.held);
	}
	/* picture.c keeps three waiting: 50 ms at 60 a second. */
	bad = sum[1] / STARTS > wanted || (trouble != HICCUPS && held > 50 * MS);
	printf("%6.3f %s on ", fps, player == LOOP ? "loop" : "step");
	printf(hz ? "%.2f Hz" : "any time", hz);
	printf("%s: uneven %.1f%%, before %.1f%%; worst start %.1f%%, held %.0f ms at most%s\n", troubles[trouble],
	       sum[1] / STARTS, sum[0] / STARTS, worst, held / MS, bad ? "   FAIL" : "");
	return bad;
}

int main(int argc, char **argv)
{
	static const double rates[] = { 23.976, 24, 25, 29.97, 30, 50, 59.94, 60 };
	static const double screens[] = { 0, 60, 59.94, 120 };
	int bad = 0;

	verbose = argc > 1 && !strcmp(argv[1], "log");
	if (argc > 1 && !strcmp(argv[1], "60"))
		shortest = 1e9 / 60;
	for (unsigned s = 0; s < sizeof(screens) / sizeof(*screens); s++)
		for (unsigned r = 0; r < sizeof(rates) / sizeof(*rates); r++)
			for (int p = 0; p < 2; p++) {
				/* A film that is not quite in step with the
				 * screen has to miss a beat now and then. */
				bad += pair(rates[r], p, screens[s], NONE, 1.5);
				/* Two or three hiccups in a hundred, and each is
				 * seen in two or three pictures. */
				bad += pair(rates[r], p, screens[s], HICCUPS, 10);
				/* After the change one start in twenty takes a
				 * second to find the new rhythm. */
				bad += pair(rates[r], p, screens[s], SPEED, 2);
				/* The controls cost the film a picture now and
				 * then. */
				bad += pair(rates[r], p, screens[s], CONTROLS, screens[s] > 60 ? 10 : 2.5);
			}
	printf("%s\n", bad ? "FAIL" : "PASS");
	return !!bad;
}
