package android.media;

/** The getters fail for what was not set, as on Android. */
public final class PlaybackParams {
	public static final int AUDIO_FALLBACK_MODE_DEFAULT = 0;
	public static final int AUDIO_FALLBACK_MODE_MUTE = 1;
	public static final int AUDIO_FALLBACK_MODE_FAIL = 2;

	private Integer audioFallbackMode;
	private Float pitch;
	private Float speed;

	private static <T> T set(T value, String name) {
		if (value == null)
			throw new IllegalStateException(name + " not set");
		return value;
	}

	public PlaybackParams allowDefaults() {
		if (audioFallbackMode == null)
			audioFallbackMode = AUDIO_FALLBACK_MODE_DEFAULT;
		if (pitch == null)
			pitch = 1.f;
		if (speed == null)
			speed = 1.f;
		return this;
	}

	public PlaybackParams setAudioFallbackMode(int mode) {
		audioFallbackMode = mode;
		return this;
	}

	public int getAudioFallbackMode() {
		return set(audioFallbackMode, "audio fallback mode");
	}

	public PlaybackParams setPitch(float pitch) {
		if (pitch < 0)
			throw new IllegalArgumentException("pitch must not be negative");
		this.pitch = pitch;
		return this;
	}

	public float getPitch() {
		return set(pitch, "pitch");
	}

	public PlaybackParams setSpeed(float speed) {
		this.speed = speed;
		return this;
	}

	public float getSpeed() {
		return set(speed, "speed");
	}
}
