/* Changed in December 2026 to run Stremio on the Switch 2. */
/*
 * pace - when the pictures of a video are shown.
 *
 * Players do not give the pictures of a film at an even pace: some in step
 * with a screen of 60 a second (33 and 50 ms apart in turn for a film of 24),
 * some when their loop comes round (10 ms sooner or later). Shown as they
 * come, a slow pan of the camera stutters. So a picture waits here until the
 * time it would have come at an even pace:
 *
 * - A screen that takes a picture whenever there is one (the Switch 2's own)
 *   gets it then: every picture is on it equally long. It wants one often: left
 *   without for 28 ms it shows the last again and then only looks for another
 *   every 28 ms, so that the pictures of a film of 24 were on it for 56 and
 *   28 ms in turn. So each is given again half way to the next (pace_again()).
 * - A screen with a rhythm of its own (most TVs) gets it at the first of its
 *   beats after that, and always at the same place within the beat. A film of
 *   24 on a screen of 60 is then two and three beats in turn, without
 *   exceptions: near the end of a beat, half a millisecond more or less would
 *   decide which one takes the picture up.
 *
 * The rhythm of the screen is learnt from when pictures came on it.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gx.h"
#include "pace.h"

#define MS 1e6

/* How long a picture is held on average: as much as one may come late. */
#define HELD (10 * MS)
/* Those that come sooner than they should are held for longer, up to this. */
#define EARLIEST (25 * MS)
/* A screen without a rhythm of its own gets one at least this often. */
#define OFTEN (25 * MS)
/* A picture stays on such a screen for 8 ms at least, and takes a few to draw. */
#define TOGETHER (11 * MS)
/* So long without a picture and what comes is not the same film going on (a
 * pause, a jump). */
#define PAUSE (300 * MS)

static struct host_lock *lock;          /* all that is below */

static void acquire(void)
{
	host_lock_acquire(host_lock_once(&lock));
}

/*
 * Something that happens at an even pace and is noticed now a little sooner,
 * now a little later: the line that fits best through its times, of which the
 * older count less and less once there are BEAT_MEMORY.
 */
struct beat {
	double at, period;      /* the last time, as the line has it, and the pace */
	unsigned n;             /* how many times it is made of; 0: nothing known */
};
#define BEAT_MEMORY 256

static void beat_next(struct beat *b, double time, double steps)
{
	double n = b->n < BEAT_MEMORY ? ++b->n : BEAT_MEMORY;
	double off = time - (b->at + b->period * steps);

	b->at += b->period * steps + off * 2 * (2 * n - 1) / (n * (n + 1));
	b->period += off * 6 / (n * (n + 1)) / steps;
}

/* ---------- the screen ---------- */

static struct beat screen;
static int screen_hz, screen_variable, astray;
static unsigned given, shown;
static uint64_t last_given;

void pace_screen(int hz, int variable)
{
	acquire();
	if (hz != screen_hz || variable != screen_variable) {
		screen_hz = hz;
		screen_variable = variable;
		screen.n = 0;
		if (variable)
			host_log("gx: screen: a picture whenever there is one, up to %d a second\n", hz);
		else
			host_log("gx: screen: %d pictures a second\n", hz);
	}
	host_lock_release(lock);
}

static struct beat film;
static double last_came;

/* The picture on the screen: how often it was given, and when to do it again. */
static unsigned times_given;
static double again;
static int fresh_next, fresh[16];       /* of those given: a picture's first time */

/* How often each picture is given, at least. */
static unsigned times_each(void)
{
	return screen_variable ? fmax(ceil(film.period / OFTEN), 1) : 1;
}

/* How long things were on the screen, in milliseconds: how often each. */
enum { LONGEST = 100 };
struct spells {
	double before;
	unsigned times[LONGEST + 1];
};

static void spell(struct spells *s, double at)
{
	s->times[(int)fmin((at - s->before) / MS + 0.5, LONGEST)]++;
	s->before = at;
}

/* The most frequent first, and forgets them. */
static void spells_text(struct spells *s, char *text, size_t room)
{
	size_t length = 0;

	*text = 0;
	for (;;) {
		int most = 0;

		for (int i = 1; i <= LONGEST; i++)
			most = s->times[i] > s->times[most] ? i : most;
		if (!s->times[most] || length + 20 > room)
			break;
		length += snprintf(text + length, room - length, "%s %d ms %u times", length ? "," : "", most, s->times[most]);
		s->times[most] = 0;
	}
	memset(s->times, 0, sizeof(s->times));
}

/* How evenly a video was on the screen, said every five seconds of it. */
static void count_shown(double at, double took, int first_time)
{
	static struct spells pictures, all;
	static double since, longest, took_sum, took_least, took_most;
	static unsigned count;
	char text[120], all_text[80];

	if (!all.before || at - all.before > PAUSE) {
		memset(&pictures, 0, sizeof(pictures));
		memset(&all, 0, sizeof(all));
		since = pictures.before = all.before = at;
		count = longest = took_sum = took_most = 0;
		return;
	}
	spell(&all, at);
	took_least = count ? fmin(took_least, took) : took;
	took_most = fmax(took_most, took);
	took_sum += took;
	count++;
	if (!first_time)
		return;
	longest = fmax(longest, at - pictures.before);   /* the list may have no room for it */
	spell(&pictures, at);
	if (at - since < 5000 * MS)
		return;
	spells_text(&pictures, text, sizeof(text));
	spells_text(&all, all_text, sizeof(all_text));
	host_log("gx: screen: a picture every %.2f ms wanted; on it for%s, %.0f ms at most; with what else was given (%u times each):%s; given %.1f ms before (%.1f to %.1f)\n",
		 film.period / MS, text, longest / MS, times_each(), all_text, took_sum / count / MS, took_least / MS, took_most / MS);
	since = at;
	count = longest = took_sum = took_most = 0;
}

void pace_taken(int first_time)
{
	double now = host_now_ns(), step;

	acquire();
	step = film.period / times_each();
	if (first_time) {
		times_given = 1;
		again = now + step;
	} else if (now >= again - step / 4) {   /* the window's do as well */
		times_given++;
		again += step;
	}
	/* The next one is due now. One that is late has the screen at once if
	 * this was not just given again. */
	if (times_given >= times_each())
		again = now + OFTEN;
	fresh_next = first_time;
	host_lock_release(lock);
}

uint64_t pace_again(void)
{
	uint64_t when;

	acquire();
	when = screen_variable && film.n > 2 && host_now_ns() - last_came < PAUSE ? again : UINT64_MAX;
	host_lock_release(lock);
	return when;
}

/* Whether a picture of the window is better shown with the video's that is due
 * then: that one would come late right after it. */
int pace_together(uint64_t due)
{
	double now = host_now_ns();
	int together;

	acquire();
	together = screen_variable && due > now && due < now + TOGETHER;
	host_lock_release(lock);
	return together;
}

void pace_given(void)
{
	acquire();
	fresh[given++ % 16] = fresh_next;
	fresh_next = 0;
	last_given = host_now_ns();
	host_lock_release(lock);
}

void pace_shown(uint64_t when_given, uint64_t at)
{
	int first_time;

	acquire();
	first_time = fresh[shown++ % 16];
	if (at && film.n > 2 && at - last_came < PAUSE)
		count_shown(at, (double)at - when_given, first_time);
	if (at && screen_hz && !screen_variable) {
		double steps = screen.n ? floor((at - screen.at) / screen.period + 0.5) : 0;

		/* Within a tenth of a beat of where it should be. One that is
		 * not was noticed late; a few in a row, and it is the rhythm
		 * that is another (or is not known after a long rest). */
		if (steps >= 1 && steps < 10 * screen_hz &&
		    fabs(at - (screen.at + steps * screen.period)) < screen.period / 10) {
			beat_next(&screen, at, steps);
			astray = 0;
		} else if (!screen.n || ++astray > 3) {
			screen = (struct beat){ .at = at, .period = 1e9 / screen_hz, .n = 1 };
			astray = 0;
		}
	}
	host_lock_release(lock);
}

int pace_in_flight(void)
{
	int one;

	acquire();
	/* A beat and what it takes to draw it. It is not waited for longer: who
	 * says when it was shown may be late, or not know. */
	one = given != shown && host_now_ns() - last_given < 20 * MS;
	host_lock_release(lock);
	return one;
}

/* ---------- a video ---------- */

/* The first beat of the screen after `due` that a picture is given at: a
 * little after the one before, so that it is ready well before the next. */
static double beat_after(double due)
{
	static int late;
	double first = screen.at + 0.15 * screen.period, close = 0.09 * screen.period;
	double near = first + floor((due - first) / screen.period + 0.5) * screen.period;
	double past = due - near;

	/* Too close to call: as the last time one was near. */
	if (fabs(past) >= close) {
		if (fabs(past) < 3 * close)
			late = past > 0;
		return past > 0 ? near + screen.period : near;
	}
	return late ? near + screen.period : near;
}

/* When a picture is given to the screen that should be on it from `at` on. */
static double given_for(double at)
{
	return screen_variable || screen.n < 16 ? at : beat_after(at);
}

uint64_t pace_picture(uint64_t now)
{
	enum { KNOWN = 16 };            /* pictures until the pace is known well */
	static double checked_at;
	static unsigned since_checked;
	static int late;
	double next = film.at + film.period, off, steps, due;

	acquire();
	/* At another speed they can come at places that look like left-out ones
	 * for ever, so the pace itself is checked as well. */
	if (film.n && ++since_checked == KNOWN) {
		if (fabs((now - checked_at) / KNOWN - film.period) > film.period / 8)
			film.n = 0;
		checked_at = now;
		since_checked = 0;
	}
	if (!film.n || now - last_came > PAUSE || (film.n > 1 && now < next - EARLIEST) ||
	    (film.n > 1 && film.n < KNOWN && now > next + 14 * MS + 34 * MS / film.n)) {
		film = (struct beat){ .at = now, .n = 1 };
		checked_at = due = now;
		since_checked = late = 0;
	} else if (film.n < KNOWN) {
		beat_next(&film, now, 1);
		due = fmax(film.at + HELD, now);
	} else if (now <= (due = given_for(next + HELD))) {
		beat_next(&film, now, 1);
		late = 0;
	} else {
		steps = floor((now - film.at) / film.period + 0.5);
		off = now - (film.at + film.period * steps);
		due = now;
		if (steps > 1 && fabs(off) < 7 * MS) {  /* some were left out */
			beat_next(&film, now, steps);
			due = given_for(film.at + HELD);
			late = 0;
		} else if (now < next + HELD + 4 * MS || late) {
			film.at = now - HELD;           /* so are those that follow */
			late = 0;
		} else {
			film.at = next;                 /* this one alone, or the first */
			late = 1;
		}
	}
	last_came = now;
	host_lock_release(lock);
	return due;
}
