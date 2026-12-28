package android.media;

public final class AudioAttributes {
	public static final int CONTENT_TYPE_UNKNOWN = 0;
	public static final int CONTENT_TYPE_SPEECH = 1;
	public static final int CONTENT_TYPE_MUSIC = 2;
	public static final int CONTENT_TYPE_MOVIE = 3;
	public static final int CONTENT_TYPE_SONIFICATION = 4;

	public static final int USAGE_UNKNOWN = 0;
	public static final int USAGE_MEDIA = 1;

	private int contentType;
	private int usage;
	private int flags;

	public int getContentType() {
		return contentType;
	}

	public int getUsage() {
		return usage;
	}

	public int getFlags() {
		return flags;
	}

	public int getVolumeControlStream() {
		return AudioManager.STREAM_MUSIC;
	}

	public static class Builder {
		private final AudioAttributes attributes = new AudioAttributes();

		public Builder() {}

		public Builder(AudioAttributes other) {
			attributes.contentType = other.contentType;
			attributes.usage = other.usage;
			attributes.flags = other.flags;
		}

		public Builder setContentType(int contentType) {
			attributes.contentType = contentType;
			return this;
		}

		public Builder setUsage(int usage) {
			attributes.usage = usage;
			return this;
		}

		public Builder setFlags(int flags) {
			attributes.flags |= flags;
			return this;
		}

		public Builder setLegacyStreamType(int streamType) {
			return this;
		}

		public AudioAttributes build() {
			return attributes;
		}
	}
}
