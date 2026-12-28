package android.media;

import java.nio.ByteBuffer;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * Plays through the host's mixer, which takes 48000 Hz, stereo or 5.1: the
 * native part fits the channels and changes the rate. Frames are counted at
 * the track's own rate.
 */
public class AudioTrack {
	public interface OnPlaybackPositionUpdateListener {
		void onMarkerReached(AudioTrack track);

		void onPeriodicNotification(AudioTrack track);
	}

	public static final int SUCCESS = 0;
	public static final int ERROR = -1;
	public static final int ERROR_BAD_VALUE = -2;
	public static final int ERROR_INVALID_OPERATION = -3;
	public static final int ERROR_DEAD_OBJECT = -6;

	public static final int PLAYSTATE_STOPPED = 1;
	public static final int PLAYSTATE_PAUSED = 2;
	public static final int PLAYSTATE_PLAYING = 3;

	public static final int MODE_STATIC = 0;
	public static final int MODE_STREAM = 1;

	public static final int STATE_UNINITIALIZED = 0;
	public static final int STATE_INITIALIZED = 1;
	public static final int STATE_NO_STATIC_DATA = 2;

	public static final int WRITE_BLOCKING = 0;
	public static final int WRITE_NON_BLOCKING = 1;

	/* the host's ring holds a third of a second */
	private static final int MAX_BUFFER_MS = 300;
	private static final int MIN_BUFFER_MS = 60;

	private static final AtomicInteger nextSessionId = new AtomicInteger(1000);

	private final int sampleRateInHz;
	private final int channelMask;
	private final int audioFormat;
	private final int bytesPerFrame;
	private final int bufferSizeInFrames;
	private final int sessionId;
	private volatile int playbackState = PLAYSTATE_STOPPED;
	private volatile float volume = 1.f;

	private final Object lock = new Object(); // of what follows
	private long track; // the native part, 0 once released
	private long framesWritten; // since the last flush
	private long framesPlayed; // as last told: it must not go back, players take that for an overflow

	public AudioTrack(int streamType, int sampleRateInHz, int channelConfig, int audioFormat, int bufferSizeInBytes, int mode) {
		this(streamType, sampleRateInHz, channelConfig, audioFormat, bufferSizeInBytes, mode, 0);
	}

	public AudioTrack(AudioAttributes attributes, AudioFormat format, int bufferSizeInBytes, int mode, int sessionId) {
		this(AudioManager.STREAM_MUSIC, format.sampleRate, format.channelMask, format.encoding, bufferSizeInBytes, mode, sessionId);
	}

	public AudioTrack(int streamType, int sampleRateInHz, int channelConfig, int audioFormat, int bufferSizeInBytes, int mode, int sessionId) {
		if (channelConfig == 2) // CHANNEL_CONFIGURATION_MONO
			channelConfig = AudioFormat.CHANNEL_OUT_MONO;
		else if (channelConfig == 3) // CHANNEL_CONFIGURATION_STEREO
			channelConfig = AudioFormat.CHANNEL_OUT_STEREO;
		if (!isSupported(sampleRateInHz, channelConfig, audioFormat))
			throw new IllegalArgumentException("not supported: " + sampleRateInHz + " Hz, channels 0x" + Integer.toHexString(channelConfig) + ", encoding " + audioFormat);
		if (mode != MODE_STREAM)
			throw new IllegalArgumentException("only MODE_STREAM is supported");
		this.sampleRateInHz = sampleRateInHz;
		this.channelMask = channelConfig;
		this.audioFormat = audioFormat;
		this.bytesPerFrame = Integer.bitCount(channelConfig) * bytesPerSample(audioFormat);
		this.sessionId = sessionId > 0 ? sessionId : newSessionId();
		int frames = bufferSizeInBytes / bytesPerFrame;
		bufferSizeInFrames = Math.max(framesIn(MIN_BUFFER_MS), Math.min(frames, framesIn(MAX_BUFFER_MS)));
		track = native_open(sampleRateInHz, channelConfig, audioFormat == AudioFormat.ENCODING_PCM_FLOAT, bufferSizeInFrames);
	}

	static int newSessionId() {
		return nextSessionId.getAndIncrement();
	}

	private int framesIn(int ms) {
		return (int)((long)sampleRateInHz * ms / 1000);
	}

	private static int bytesPerSample(int audioFormat) {
		return audioFormat == AudioFormat.ENCODING_PCM_FLOAT ? 4 : 2;
	}

	private static boolean isSupported(int sampleRateInHz, int channelConfig, int audioFormat) {
		return sampleRateInHz >= 4000 && sampleRateInHz <= 192000
		    && (channelConfig & 0x1ffc) != 0 && (channelConfig & ~0x1ffc) == 0
		    && (audioFormat == AudioFormat.ENCODING_PCM_16BIT || audioFormat == AudioFormat.ENCODING_PCM_FLOAT || audioFormat == AudioFormat.ENCODING_DEFAULT);
	}

	public static int getMinBufferSize(int sampleRateInHz, int channelConfig, int audioFormat) {
		if (!isSupported(sampleRateInHz, channelConfig, audioFormat))
			return ERROR_BAD_VALUE;
		return (int)((long)sampleRateInHz * MIN_BUFFER_MS / 1000) * Integer.bitCount(channelConfig) * bytesPerSample(audioFormat);
	}

	public static int getNativeOutputSampleRate(int streamType) {
		return 48000;
	}

	public static float getMinVolume() {
		return 0.f;
	}

	public static float getMaxVolume() {
		return 1.f;
	}

	public int getState() {
		synchronized (lock) {
			return track != 0 ? STATE_INITIALIZED : STATE_UNINITIALIZED;
		}
	}

	public int getPlayState() {
		return playbackState;
	}

	public int getAudioSessionId() {
		return sessionId;
	}

	public int getSampleRate() {
		return sampleRateInHz;
	}

	public int getPlaybackRate() {
		return sampleRateInHz;
	}

	public int getChannelConfiguration() {
		return channelMask;
	}

	public int getChannelCount() {
		return Integer.bitCount(channelMask);
	}

	public int getAudioFormat() {
		return audioFormat;
	}

	public AudioFormat getFormat() {
		return new AudioFormat.Builder().setSampleRate(sampleRateInHz).setChannelMask(channelMask).setEncoding(audioFormat).build();
	}

	public int getStreamType() {
		return AudioManager.STREAM_MUSIC;
	}

	public int getBufferSizeInFrames() {
		return bufferSizeInFrames;
	}

	/* Hidden in Android's API, but MPV asks for it and gives up without. */
	public int getLatency() {
		return (int)((long)bufferSizeInFrames * 1000 / sampleRateInHz);
	}

	public int getUnderrunCount() {
		return 0;
	}

	public void setPlaybackPositionUpdateListener(OnPlaybackPositionUpdateListener listener) {}

	public int setPositionNotificationPeriod(int periodInFrames) {
		return ERROR_INVALID_OPERATION;
	}

	public int setStereoVolume(float leftVolume, float rightVolume) {
		return setVolume((leftVolume + rightVolume) / 2);
	}

	/* Heard after what is waiting to be played, a third of a second at most. */
	public int setVolume(float volume) {
		this.volume = Math.max(0.f, Math.min(volume, 1.f));
		return SUCCESS;
	}

	public void play() {
		synchronized (lock) {
			if (track == 0)
				throw new IllegalStateException("play() called on uninitialized AudioTrack.");
			playbackState = PLAYSTATE_PLAYING;
			native_pause(track, false);
		}
	}

	public void pause() {
		synchronized (lock) {
			if (track == 0)
				throw new IllegalStateException("pause() called on uninitialized AudioTrack.");
			playbackState = PLAYSTATE_PAUSED;
			native_pause(track, true);
		}
	}

	/* What was written is still played. */
	public void stop() {
		synchronized (lock) {
			if (track == 0)
				throw new IllegalStateException("stop() called on uninitialized AudioTrack.");
			playbackState = PLAYSTATE_STOPPED;
			native_pause(track, false);
		}
	}

	public void flush() {
		synchronized (lock) {
			if (track == 0 || playbackState == PLAYSTATE_PLAYING)
				return;
			native_flush(track);
			framesWritten = 0;
			framesPlayed = 0;
		}
	}

	public void release() {
		synchronized (lock) {
			playbackState = PLAYSTATE_STOPPED;
			if (track != 0)
				native_close(track);
			track = 0;
		}
	}

	@Override
	@SuppressWarnings("deprecation")
	protected void finalize() {
		release();
	}

	public int getPlaybackHeadPosition() {
		synchronized (lock) {
			if (track != 0)
				framesPlayed = Math.max(framesPlayed, framesWritten - native_queued(track));
			return (int)framesPlayed;
		}
	}

	/* The host does not say when a frame was heard. */
	public boolean getTimestamp(AudioTimestamp timestamp) {
		return false;
	}

	/* data: an array, or a direct buffer */
	private int write(Object data, int offsetInBytes, int sizeInBytes, boolean blocking) {
		int frames = sizeInBytes / bytesPerFrame;
		int done = 0;

		while (true) {
			synchronized (lock) {
				if (track == 0)
					return ERROR_INVALID_OPERATION;
				int taken = native_write(track, data, data instanceof ByteBuffer, offsetInBytes + done * bytesPerFrame, frames - done, volume);
				framesWritten += taken;
				done += taken;
				// paused or stopped, a full buffer would never have room again
				if (done == frames || !blocking || (taken == 0 && playbackState != PLAYSTATE_PLAYING))
					return done * bytesPerFrame;
			}
			try {
				Thread.sleep(5);
			} catch (InterruptedException e) {
				Thread.currentThread().interrupt();
				return done * bytesPerFrame;
			}
		}
	}

	private static boolean outside(int offset, int size, int length) {
		return offset < 0 || size < 0 || offset > length - size;
	}

	public int write(byte[] audioData, int offsetInBytes, int sizeInBytes) {
		return write(audioData, offsetInBytes, sizeInBytes, WRITE_BLOCKING);
	}

	public int write(byte[] audioData, int offsetInBytes, int sizeInBytes, int writeMode) {
		if (outside(offsetInBytes, sizeInBytes, audioData.length))
			return ERROR_BAD_VALUE;
		return write(audioData, offsetInBytes, sizeInBytes, writeMode == WRITE_BLOCKING);
	}

	public int write(short[] audioData, int offsetInShorts, int sizeInShorts) {
		return write(audioData, offsetInShorts, sizeInShorts, WRITE_BLOCKING);
	}

	public int write(short[] audioData, int offsetInShorts, int sizeInShorts, int writeMode) {
		if (outside(offsetInShorts, sizeInShorts, audioData.length))
			return ERROR_BAD_VALUE;
		int ret = write(audioData, offsetInShorts * 2, sizeInShorts * 2, writeMode == WRITE_BLOCKING);
		return ret < 0 ? ret : ret / 2;
	}

	public int write(float[] audioData, int offsetInFloats, int sizeInFloats, int writeMode) {
		if (audioFormat != AudioFormat.ENCODING_PCM_FLOAT)
			return ERROR_INVALID_OPERATION;
		if (outside(offsetInFloats, sizeInFloats, audioData.length))
			return ERROR_BAD_VALUE;
		int ret = write(audioData, offsetInFloats * 4, sizeInFloats * 4, writeMode == WRITE_BLOCKING);
		return ret < 0 ? ret : ret / 4;
	}

	public int write(ByteBuffer audioData, int sizeInBytes, int writeMode) {
		if (sizeInBytes < 0 || sizeInBytes > audioData.remaining())
			return ERROR_BAD_VALUE;
		int ret = audioData.isDirect() ? write(audioData, audioData.position(), sizeInBytes, writeMode == WRITE_BLOCKING) : write(audioData.array(), audioData.arrayOffset() + audioData.position(), sizeInBytes, writeMode == WRITE_BLOCKING);
		if (ret > 0)
			audioData.position(audioData.position() + ret);
		return ret;
	}

	public int write(ByteBuffer audioData, int sizeInBytes, int writeMode, long timestamp) {
		return write(audioData, sizeInBytes, writeMode);
	}

	/* 0 if the host has no stream left. It is open paused. */
	private static native long native_open(int sampleRate, int channelMask, boolean isFloat, int bufferSizeInFrames);
	private static native int native_write(long track, Object data, boolean isBuffer, int offsetInBytes, int frames, float volume);
	private static native int native_queued(long track);
	private static native void native_pause(long track, boolean pause);
	private static native void native_flush(long track);
	private static native void native_close(long track);

	public static class Builder {
		private AudioAttributes attributes = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).build();
		private AudioFormat format = new AudioFormat.Builder().setSampleRate(48000).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build();
		private int bufferSizeInBytes;
		private int transferMode = MODE_STREAM;
		private int sessionId;

		public Builder setAudioAttributes(AudioAttributes attributes) {
			this.attributes = attributes;
			return this;
		}

		public Builder setAudioFormat(AudioFormat format) {
			this.format = format;
			return this;
		}

		public Builder setBufferSizeInBytes(int bufferSizeInBytes) {
			this.bufferSizeInBytes = bufferSizeInBytes;
			return this;
		}

		public Builder setTransferMode(int mode) {
			transferMode = mode;
			return this;
		}

		public Builder setSessionId(int sessionId) {
			this.sessionId = sessionId;
			return this;
		}

		public Builder setPerformanceMode(int performanceMode) {
			return this;
		}

		public AudioTrack build() {
			try {
				return new AudioTrack(attributes, format, bufferSizeInBytes, transferMode, sessionId);
			} catch (IllegalArgumentException e) {
				throw new UnsupportedOperationException(e.getMessage());
			}
		}
	}
}
