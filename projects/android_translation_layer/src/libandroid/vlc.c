/*
 * What LibVLC for Android asks of VLC, fitted to what there is here.
 *
 * The linker takes functions named bionic_* in place of the library's own.
 */
#include <glib.h>
#include <jni.h>

// FIXME: put the header in a common place
#include "../api-impl-jni/defines.h"
#include "../api-impl-jni/util.h"
#include "original.h"

typedef struct libvlc_instance_t libvlc_instance_t;
typedef struct libvlc_media_t libvlc_media_t;
typedef struct libvlc_media_player_t libvlc_media_player_t;

enum { BUFFERING = 0x103, PLAYING = 0x104, TIME_CHANGED = 0x10b, POSITION_CHANGED, TRACK_ADDED = 0x114, TRACK_DELETED, TRACK_SELECTED };

struct libvlc_event {
	int type;
	void *player;
	int track_type;
	int track_id;
};
typedef void (*libvlc_callback)(const struct libvlc_event *event, void *data);

static struct original_library vlc = { "libvlc.so" };

/* VLC would draw in 16-bit colour. Surfaces here take a video's own YUV, which is what VLC decodes to. */
libvlc_instance_t *bionic_libvlc_new(int argc, const char *const *argv)
{
	libvlc_instance_t *(*real)(int, const char *const *) = original(&vlc, "libvlc_new");
	g_autofree const char **args = g_memdup2(argv, argc * sizeof(*argv));

	for (int i = 1; i < argc; i++) {
		if (g_str_equal(args[i - 1], "--android-display-chroma") && g_str_equal(args[i], "RV16"))
			args[i] = "YV12";
	}
	return real(argc, args);
}

/* What VLC gets from the internet it gets through FilmServer, if it is a film.
 *
 * When a film comes too late, VLC throws away what it has and goes on from there: the picture stands still until the next whole
 * one, which can be 10 s away. Lateness beyond clock-jitter it takes as an error of the clock, and only shows what follows later. */
libvlc_media_t *bionic_libvlc_media_new_location(libvlc_instance_t *instance, const char *address)
{
	libvlc_media_t *(*real)(libvlc_instance_t *, const char *) = original(&vlc, "libvlc_media_new_location");
	JNIEnv *env = get_jni_env();
	jstring ours = J__FilmServer__address(env, _JSTRING(address));
	const char *chars = _CSTRING(ours);
	void (*add_option)(libvlc_media_t *, const char *) = original(&vlc, "libvlc_media_add_option");
	libvlc_media_t *media = real(instance, chars);

	(*env)->ReleaseStringUTFChars(env, ours, chars);
	if (media)
		add_option(media, ":clock-jitter=-1");
	return media;
}

/* Android 5 and later are asked for MediaCodec's C functions. Here only the Java class decodes, which VLC can use too. */
void bionic_libvlc_media_add_option(libvlc_media_t *media, const char *option)
{
	void (*real)(libvlc_media_t *, const char *) = original(&vlc, "libvlc_media_add_option");
	g_autoptr(GString) ours = g_string_new(option);

	if (g_str_has_prefix(option, ":codec="))
		g_string_replace(ours, "mediacodec_ndk", "mediacodec_jni", 0);
	real(media, ours->str);
}

/* VLC mixes a film down to two channels unless its Java part has seen a receiver that decodes Dolby or DTS. The host
 * plays more, or mixes them down itself. */
int bionic_libvlc_media_player_play(libvlc_media_player_t *player)
{
	void (*set_device)(libvlc_media_player_t *, const char *, const char *) = original(&vlc, "libvlc_audio_output_device_set");
	int (*real)(libvlc_media_player_t *) = original(&vlc, "libvlc_media_player_play");

	set_device(player, NULL, "pcm");
	return real(player);
}

static libvlc_callback told;        /* LibVLC has one function for all of its events */
static void *tracks_to_tell;        /* the player that has found tracks since */

/* VLC says four times a second how far a film is, but if the film has chapters, after each packet that it reads: that can be
 * 1200 times a second, and each time is work for the app's main thread, enough to fill it. */
static gboolean is_too_soon(int type)
{
	static gint64 last[2];
	gint64 *told_at = &last[type - TIME_CHANGED], now = g_get_monotonic_time();

	if (now - *told_at < 200000)
		return TRUE;
	*told_at = now;
	return FALSE;
}

/* LibVLC's Java part reads the list of tracks at the first news of one and never again, but VLC tells of each before
 * it opens the decoder and looks for the next: the list could lack the sound or the subtitles. So the news waits until
 * the player goes on. */
static void on_player_event(const struct libvlc_event *event, void *data)
{
	gboolean about_tracks = event->type >= TRACK_ADDED && event->type <= TRACK_SELECTED;

	if ((event->type == TIME_CHANGED || event->type == POSITION_CHANGED) && is_too_soon(event->type))
		return;
	if (event->type == TRACK_ADDED)
		g_atomic_pointer_set(&tracks_to_tell, event->player);
	if (about_tracks && g_atomic_pointer_get(&tracks_to_tell) == event->player)
		return;
	told(event, data);
	if (g_atomic_pointer_compare_and_exchange(&tracks_to_tell, event->player, NULL))
		told(&(struct libvlc_event){ .type = TRACK_ADDED, .player = event->player, .track_type = -1, .track_id = -1 }, data);
}

static gboolean is_ours(int type)
{
	return type == BUFFERING || type == PLAYING || type == TIME_CHANGED || type == POSITION_CHANGED || (type >= TRACK_ADDED && type <= TRACK_SELECTED);
}

int bionic_libvlc_event_attach(void *manager, int type, libvlc_callback callback, void *data)
{
	int (*real)(void *, int, libvlc_callback, void *) = original(&vlc, "libvlc_event_attach");

	if (is_ours(type)) {
		told = callback;
		callback = on_player_event;
	}
	return real(manager, type, callback, data);
}

void bionic_libvlc_event_detach(void *manager, int type, libvlc_callback callback, void *data)
{
	void (*real)(void *, int, libvlc_callback, void *) = original(&vlc, "libvlc_event_detach");

	real(manager, type, is_ours(type) ? on_player_event : callback, data);
}
