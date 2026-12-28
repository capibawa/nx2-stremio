package android.media;

public final class AudioFormat {
	public static final int ENCODING_INVALID = 0;
	public static final int ENCODING_DEFAULT = 1;
	public static final int ENCODING_PCM_16BIT = 2;
	public static final int ENCODING_PCM_8BIT = 3;
	public static final int ENCODING_PCM_FLOAT = 4;
	public static final int ENCODING_AC3 = 5;
	public static final int ENCODING_E_AC3 = 6;
	public static final int ENCODING_DTS = 7;
	public static final int ENCODING_DTS_HD = 8;
	public static final int ENCODING_AAC_LC = 10;
	public static final int ENCODING_IEC61937 = 13;
	public static final int ENCODING_DOLBY_TRUEHD = 14;

	public static final int CHANNEL_INVALID = 0;
	public static final int CHANNEL_OUT_DEFAULT = 1;
	public static final int CHANNEL_OUT_FRONT_LEFT = 0x4;
	public static final int CHANNEL_OUT_FRONT_RIGHT = 0x8;
	public static final int CHANNEL_OUT_FRONT_CENTER = 0x10;
	public static final int CHANNEL_OUT_LOW_FREQUENCY = 0x20;
	public static final int CHANNEL_OUT_BACK_LEFT = 0x40;
	public static final int CHANNEL_OUT_BACK_RIGHT = 0x80;
	public static final int CHANNEL_OUT_FRONT_LEFT_OF_CENTER = 0x100;
	public static final int CHANNEL_OUT_FRONT_RIGHT_OF_CENTER = 0x200;
	public static final int CHANNEL_OUT_BACK_CENTER = 0x400;
	public static final int CHANNEL_OUT_SIDE_LEFT = 0x800;
	public static final int CHANNEL_OUT_SIDE_RIGHT = 0x1000;
	public static final int CHANNEL_OUT_MONO = CHANNEL_OUT_FRONT_LEFT;
	public static final int CHANNEL_OUT_STEREO = CHANNEL_OUT_FRONT_LEFT | CHANNEL_OUT_FRONT_RIGHT;
	public static final int CHANNEL_OUT_QUAD = CHANNEL_OUT_STEREO | CHANNEL_OUT_BACK_LEFT | CHANNEL_OUT_BACK_RIGHT;
	public static final int CHANNEL_OUT_SURROUND = CHANNEL_OUT_STEREO | CHANNEL_OUT_FRONT_CENTER | CHANNEL_OUT_BACK_CENTER;
	public static final int CHANNEL_OUT_5POINT1 = CHANNEL_OUT_QUAD | CHANNEL_OUT_FRONT_CENTER | CHANNEL_OUT_LOW_FREQUENCY;
	public static final int CHANNEL_OUT_7POINT1 = CHANNEL_OUT_5POINT1 | CHANNEL_OUT_FRONT_LEFT_OF_CENTER | CHANNEL_OUT_FRONT_RIGHT_OF_CENTER;
	public static final int CHANNEL_OUT_7POINT1_SURROUND = CHANNEL_OUT_5POINT1 | CHANNEL_OUT_SIDE_LEFT | CHANNEL_OUT_SIDE_RIGHT;

	int sampleRate;
	int channelMask;
	int channelIndexMask;
	int encoding = ENCODING_PCM_16BIT;

	public int getSampleRate() {
		return sampleRate;
	}

	public int getChannelMask() {
		return channelMask;
	}

	public int getChannelIndexMask() {
		return channelIndexMask;
	}

	public int getChannelCount() {
		return Integer.bitCount(channelMask != 0 ? channelMask : channelIndexMask);
	}

	public int getEncoding() {
		return encoding;
	}

	public static class Builder {
		private final AudioFormat audioFormat = new AudioFormat();

		public Builder() {}

		public Builder(AudioFormat other) {
			audioFormat.sampleRate = other.sampleRate;
			audioFormat.channelMask = other.channelMask;
			audioFormat.channelIndexMask = other.channelIndexMask;
			audioFormat.encoding = other.encoding;
		}

		public Builder setSampleRate(int sampleRate) {
			audioFormat.sampleRate = sampleRate;
			return this;
		}

		public Builder setChannelMask(int channelMask) {
			audioFormat.channelMask = channelMask;
			return this;
		}

		public Builder setChannelIndexMask(int channelIndexMask) {
			audioFormat.channelIndexMask = channelIndexMask;
			return this;
		}

		public Builder setEncoding(int encoding) {
			audioFormat.encoding = encoding;
			return this;
		}

		public AudioFormat build() {
			return audioFormat;
		}
	}
}
