/* sound.c - sound. */
#include <stdlib.h>
#include <string.h>
#include "nx.h"
#include "sound.h"

/*
 * What the guest's libasound (guest/asound.c) plays goes to the console's
 * audio output: 48000 frames a second of two samples of 16 bits, which is
 * also what a program asks for, or of six (a film's 5.1). The guest's thread
 * leaves the frames in a ring; a thread of ours hands them to the system a
 * chunk at a time, keeping a couple of chunks ahead of what is being played.
 */
#define AUDIO_RING 16384                /* frames: a third of a second, each stream */
#define AUDIO_CHUNK 1024                /* frames: a page of memory, as the system wants */
#define AUDIO_CHUNKS 4
#define AUDIO_AHEAD 3
/*
 * Streams played at once, mixed here: a program may open several, and with
 * one only the second was refused.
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

	rc = auduOpenAudioRendererManager(&manager);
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
			__atomic_store_n(&nx_last_heard, host_now_ns(), __ATOMIC_RELAXED);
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
			svcSetThreadCoreMask(thread.handle, -3, nx_cores);
			nx_know_thread(thread.handle, "audio");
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

/* Once no thread is left that plays. */
void nx_sound_close(void)
{
	serviceClose(&audio_device);
}
