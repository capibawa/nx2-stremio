#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gxhost.h>

#include "../defines.h"
#include "../util.h"

#include "../generated_headers/android_media_AudioTrack.h"

#define HOST_RATE 48000
#define TAPS 32
#define PIECE 1024
#define MOST 6                  // channels the host takes

struct track {
	long stream;            // the host's
	int rate;
	int channels;
	int host_channels;      // MOST for surround sound, else 2
	gboolean is_float;
	int buffer_frames;
	float gains[16][MOST];  // what each channel gives to each of the host's
	/* From one rate to another: between two frames there are up-1 more, of
	 * which every down-th is kept. Not used if the rate is the host's. */
	int up, down;
	int phase;              // of the next frame, in 1/up of a frame of ours
	float *filter;          // TAPS for each phase
	int kept;               // frames at the start of input from before
	float input[TAPS + PIECE][MOST];
};

/* Which of the host's channels (front left, right, center, low frequency, back left, right) plays a track's.
 * If the console has two only, the host mixes down. */
static void set_gains(struct track *track, int mask)
{
	// Android's order: ..., back left, right, left and right of center, back center, side left, right
	static const int where[][2] = {{0}, {1}, {2}, {3}, {4}, {5}, {0}, {1}, {4, 5}, {4}, {5}};
	int back = mask >> 2 & 0x30, side = mask >> 2 & 0x600;
	int channel = 0;

	if (track->channels == 1) {
		track->gains[0][0] = track->gains[0][1] = 1;
		return;
	}
	for (int i = 0; i < G_N_ELEMENTS(where); i++) {
		float gain = 1;

		if (!(mask & 4 << i))
			continue;
		// two that share one, or one on two
		if ((back && side && (1 << i & (back | side))) || where[i][1])
			gain = M_SQRT1_2;
		track->gains[channel][where[i][0]] = gain;
		if (where[i][1])
			track->gains[channel][where[i][1]] = gain;
		channel++;
	}
}

/* A low-pass filter at the lower of the two rates' limits: a sinc under a Blackman window */
static void set_filter(struct track *track)
{
	int a = HOST_RATE, b = track->rate;
	double cutoff = track->rate > HOST_RATE ? (double)HOST_RATE / track->rate : 1;

	while (b) {
		int rest = a % b;
		a = b;
		b = rest;
	}
	track->up = HOST_RATE / a;
	track->down = track->rate / a;
	track->filter = malloc(sizeof(float) * TAPS * track->up);
	for (int phase = 0; phase < track->up; phase++) {
		float *taps = track->filter + phase * TAPS;
		double sum = 0;
		for (int i = 0; i < TAPS; i++) {
			double x = i - (TAPS / 2 - 1) - (double)phase / track->up;
			double turn = 2 * M_PI * (x + TAPS / 2) / TAPS;
			double window = .42 - .5 * cos(turn) + .08 * cos(2 * turn);
			taps[i] = window * (fabs(x) < 1e-9 ? cutoff : sin(M_PI * cutoff * x) / (M_PI * x));
			sum += taps[i];
		}
		for (int i = 0; i < TAPS; i++)
			taps[i] /= sum;
	}
}

JNIEXPORT jlong JNICALL Java_android_media_AudioTrack_native_1open(JNIEnv *env, jclass class, jint rate, jint mask, jboolean is_float, jint buffer_frames)
{
	struct track *track;
	int channels = __builtin_popcount(mask);
	int host_channels = channels > 2 ? MOST : 2;
	long stream = gx_audio_stream_open(HOST_RATE, host_channels);

	if (stream < 0) {
		fprintf(stderr, "AudioTrack: the host has no sound stream left\n");
		return 0;
	}
	gx_audio_stream_pause(stream, 1);
	track = calloc(1, sizeof(struct track));
	track->stream = stream;
	track->rate = rate;
	track->channels = channels;
	track->host_channels = host_channels;
	track->is_float = is_float;
	track->buffer_frames = buffer_frames;
	set_gains(track, mask);
	if (rate != HOST_RATE)
		set_filter(track);
	return _INTPTR(track);
}

static int queued(struct track *track)
{
	return ((int64_t)gx_audio_stream_queued(track->stream) * track->rate + HOST_RATE - 1) / HOST_RATE;
}

JNIEXPORT jint JNICALL Java_android_media_AudioTrack_native_1queued(JNIEnv *env, jclass class, jlong track)
{
	return queued(_PTR(track));
}

/* Gives the host frames at its rate. They fit: the track's buffer is smaller than the host's. */
static void give(struct track *track, const float (*frames)[MOST], int count)
{
	int16_t out[PIECE * MOST];
	int channels = track->host_channels;

	while (count > 0) {
		int n = MIN(count, PIECE);
		for (int i = 0; i < n; i++) {
			for (int channel = 0; channel < channels; channel++)
				out[i * channels + channel] = lrintf(CLAMP(frames[i][channel], -1.f, 32767 / 32768.f) * 32768);
		}
		if (gx_audio_stream_write(track->stream, out, n) != n)
			fprintf(stderr, "AudioTrack: sound was lost\n");
		frames += n;
		count -= n;
	}
}

/* Changes the rate of what is in input, keeping what the next frames need */
static void resample(struct track *track, int count)
{
	float out[PIECE][MOST];
	int at = 0, made = 0;

	while (at + TAPS <= count) {
		const float *taps = track->filter + track->phase * TAPS;
		for (int channel = 0; channel < track->host_channels; channel++) {
			float sum = 0;
			for (int i = 0; i < TAPS; i++)
				sum += taps[i] * track->input[at + i][channel];
			out[made][channel] = sum;
		}
		if (++made == PIECE) {
			give(track, out, made);
			made = 0;
		}
		track->phase += track->down;
		at += track->phase / track->up;
		track->phase %= track->up;
	}
	give(track, out, made);
	track->kept = count - at;
	memmove(track->input, track->input + at, sizeof(track->input[0]) * track->kept);
}

static int write_frames(struct track *track, const uint8_t *data, int frames, float volume)
{
	int room = track->buffer_frames - queued(track);
	int size = track->is_float ? 4 : 2;

	frames = MIN(frames, MAX(room, 0));
	for (int done = 0; done < frames;) {
		int n = MIN(frames - done, PIECE);
		int from = track->filter ? track->kept : 0;
		for (int i = 0; i < n; i++) {
			float sums[MOST] = {0};
			for (int channel = 0; channel < track->channels; channel++, data += size) {
				// the data may be anywhere
				float sample;
				if (track->is_float) {
					memcpy(&sample, data, 4);
				} else {
					int16_t whole;
					memcpy(&whole, data, 2);
					sample = whole / 32768.f;
				}
				for (int to = 0; to < track->host_channels; to++)
					sums[to] += sample * track->gains[channel][to];
			}
			for (int to = 0; to < track->host_channels; to++)
				track->input[from + i][to] = sums[to] * volume;
		}
		if (track->filter)
			resample(track, from + n);
		else
			give(track, track->input, n);
		done += n;
	}
	return frames;
}

JNIEXPORT jint JNICALL Java_android_media_AudioTrack_native_1write(JNIEnv *env, jclass class, jlong track, jobject data, jboolean is_buffer, jint offset, jint frames, jfloat volume)
{
	void *bytes;
	int ret;

	if (is_buffer)
		return write_frames(_PTR(track), (uint8_t *)(*env)->GetDirectBufferAddress(env, data) + offset, frames, volume);
	bytes = (*env)->GetPrimitiveArrayCritical(env, data, NULL);
	ret = write_frames(_PTR(track), (uint8_t *)bytes + offset, frames, volume);
	(*env)->ReleasePrimitiveArrayCritical(env, data, bytes, JNI_ABORT);
	return ret;
}

JNIEXPORT void JNICALL Java_android_media_AudioTrack_native_1pause(JNIEnv *env, jclass class, jlong track, jboolean pause)
{
	gx_audio_stream_pause(((struct track *)_PTR(track))->stream, pause);
}

JNIEXPORT void JNICALL Java_android_media_AudioTrack_native_1flush(JNIEnv *env, jclass class, jlong track_ptr)
{
	struct track *track = _PTR(track_ptr);
	gx_audio_stream_drop(track->stream);
	track->kept = track->phase = 0;
}

JNIEXPORT void JNICALL Java_android_media_AudioTrack_native_1close(JNIEnv *env, jclass class, jlong track_ptr)
{
	struct track *track = _PTR(track_ptr);
	gx_audio_stream_close(track->stream);
	free(track->filter);
	free(track);
}
