package android.media;

import android.util.Range;

public class MediaCodecInfo {

	final int hostCodec;
	private String name;
	private String mime;

	MediaCodecInfo(int hostCodec, String name, String mime) {
		this.hostCodec = hostCodec;
		this.name = name;
		this.mime = mime;
	}

	public String getName() {
		return name;
	}

	public boolean isEncoder() {
		return false;
	}

	public boolean isSoftwareOnly() {
		return false;
	}

	public String[] getSupportedTypes() {
		return new String[] {mime};
	}

	public CodecCapabilities getCapabilitiesForType(String type) {
		CodecCapabilities caps = new CodecCapabilities();
		if ("video/avc".equals(type)) {
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.AVCProfileBaseline, CodecProfileLevel.AVCLevel52),
				new CodecProfileLevel(CodecProfileLevel.AVCProfileMain, CodecProfileLevel.AVCLevel52),
				new CodecProfileLevel(CodecProfileLevel.AVCProfileHigh, CodecProfileLevel.AVCLevel52),
				new CodecProfileLevel(CodecProfileLevel.AVCProfileHigh10, CodecProfileLevel.AVCLevel52),
				new CodecProfileLevel(CodecProfileLevel.AVCProfileHigh422, CodecProfileLevel.AVCLevel52),
				new CodecProfileLevel(CodecProfileLevel.AVCProfileHigh444, CodecProfileLevel.AVCLevel52),
			};
		} else if ("video/x-vnd.on2.vp9".equals(type)) {
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.VP9Profile0, CodecProfileLevel.VP9Level52),
				new CodecProfileLevel(CodecProfileLevel.VP9Profile2, CodecProfileLevel.VP9Level52),
				new CodecProfileLevel(CodecProfileLevel.VP9Profile2HDR, CodecProfileLevel.VP9Level52),
			};
		} else if ("video/av01".equals(type)) {
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.AV1ProfileMain8, CodecProfileLevel.AV1Level52),
				new CodecProfileLevel(CodecProfileLevel.AV1ProfileMain10, CodecProfileLevel.AV1Level52),
				new CodecProfileLevel(CodecProfileLevel.AV1ProfileMain10HDR10, CodecProfileLevel.AV1Level52),
			};
		} else if ("video/x-vnd.on2.vp8".equals(type)) {
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.VP8ProfileMain, CodecProfileLevel.VP8LevelMain),
			};
		} else if ("video/hevc".equals(type)) {
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.HEVCProfileMain, CodecProfileLevel.HEVCHighTierLevel52),
				new CodecProfileLevel(CodecProfileLevel.HEVCProfileMain10, CodecProfileLevel.HEVCHighTierLevel52),
				new CodecProfileLevel(CodecProfileLevel.HEVCProfileMain10HDR10, CodecProfileLevel.HEVCHighTierLevel52),
			};
			/* FFmpeg takes a new size in the middle of a video, the hardware does not. VLC 3.0.24 loses an
			 * HEVC video's first picture with a decoder that has to be started again for that. */
			caps.adaptive = true;
		} else if ("video/dolby-vision".equals(type)) {
			/* HEVC without ordinary colours; the other profiles have some and are played as HEVC */
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.DolbyVisionProfileDvheStn, CodecProfileLevel.DolbyVisionLevelUhd60),
			};
			caps.adaptive = true;
		} else if ("video/mp4v-es".equals(type)) {
			caps.profileLevels = new CodecProfileLevel[] {
				new CodecProfileLevel(CodecProfileLevel.MPEG4ProfileSimple, CodecProfileLevel.MPEG4Level6),
				new CodecProfileLevel(CodecProfileLevel.MPEG4ProfileAdvancedSimple, CodecProfileLevel.MPEG4Level6),
			};
		}
		return caps;
	}

	public static class CodecCapabilities {

		public static final int COLOR_FormatYUV420Planar = 0x13;
		public static final String FEATURE_AdaptivePlayback = "adaptive-playback";

		public CodecProfileLevel[] profileLevels;
		public int[] colorFormats = {COLOR_FormatYUV420Planar};
		private boolean adaptive;

		public boolean isFeatureSupported(String feature) {
			return adaptive && FEATURE_AdaptivePlayback.equals(feature);
		}

		public boolean isFeatureRequired(String feature) {
			return false;
		}

		public AudioCapabilities getAudioCapabilities() {
			return new AudioCapabilities();
		}

		public VideoCapabilities getVideoCapabilities() {
			return new VideoCapabilities();
		}

		public int getMaxSupportedInstances() {
			return 1;
		}
	}

	public static final class CodecProfileLevel {

		public int profile;
		public int level;

		public CodecProfileLevel() {}

		public CodecProfileLevel(int profile, int level) {
			this.profile = profile;
			this.level = level;
		}

		// MPEG-4 profiles and the highest level
		public static final int MPEG4ProfileSimple = 0x01;
		public static final int MPEG4ProfileAdvancedSimple = 0x8000;
		public static final int MPEG4Level6 = 0x100;

		// AVC profiles
		public static final int AVCProfileBaseline = 0x01;
		public static final int AVCProfileMain = 0x02;
		public static final int AVCProfileExtended = 0x04;
		public static final int AVCProfileHigh = 0x08;
		public static final int AVCProfileHigh10 = 0x10;
		public static final int AVCProfileHigh422 = 0x20;
		public static final int AVCProfileHigh444 = 0x40;

		// AVC levels
		public static final int AVCLevel1 = 0x01;
		public static final int AVCLevel1b = 0x02;
		public static final int AVCLevel11 = 0x04;
		public static final int AVCLevel12 = 0x08;
		public static final int AVCLevel13 = 0x10;
		public static final int AVCLevel2 = 0x20;
		public static final int AVCLevel21 = 0x40;
		public static final int AVCLevel22 = 0x80;
		public static final int AVCLevel3 = 0x100;
		public static final int AVCLevel31 = 0x200;
		public static final int AVCLevel32 = 0x400;
		public static final int AVCLevel4 = 0x800;
		public static final int AVCLevel41 = 0x1000;
		public static final int AVCLevel42 = 0x2000;
		public static final int AVCLevel5 = 0x4000;
		public static final int AVCLevel51 = 0x8000;
		public static final int AVCLevel52 = 0x10000;
		public static final int AVCLevel6 = 0x20000;
		public static final int AVCLevel61 = 0x40000;
		public static final int AVCLevel62 = 0x80000;

		// VP9 profiles
		public static final int VP9Profile0 = 0x01;
		public static final int VP9Profile1 = 0x02;
		public static final int VP9Profile2 = 0x04;
		public static final int VP9Profile3 = 0x08;
		public static final int VP9Profile2HDR = 0x1000;
		public static final int VP9Profile3HDR = 0x2000;
		public static final int VP9Profile2HDR10Plus = 0x4000;
		public static final int VP9Profile3HDR10Plus = 0x8000;

		// VP9 levels
		public static final int VP9Level1 = 0x1;
		public static final int VP9Level11 = 0x2;
		public static final int VP9Level2 = 0x4;
		public static final int VP9Level21 = 0x8;
		public static final int VP9Level3 = 0x10;
		public static final int VP9Level31 = 0x20;
		public static final int VP9Level4 = 0x40;
		public static final int VP9Level41 = 0x80;
		public static final int VP9Level5 = 0x100;
		public static final int VP9Level51 = 0x200;
		public static final int VP9Level52 = 0x400;
		public static final int VP9Level6 = 0x800;
		public static final int VP9Level61 = 0x1000;
		public static final int VP9Level62 = 0x2000;

		// VP8 profile/level
		public static final int VP8ProfileMain = 0x01;
		public static final int VP8LevelMain = 0x01;

		// AV1 profiles
		public static final int AV1ProfileMain8 = 0x1;
		public static final int AV1ProfileMain10 = 0x2;
		public static final int AV1ProfileMain10HDR10 = 0x1000;
		public static final int AV1ProfileMain10HDR10Plus = 0x2000;

		// AV1 levels
		public static final int AV1Level2 = 0x1;
		public static final int AV1Level21 = 0x2;
		public static final int AV1Level22 = 0x4;
		public static final int AV1Level23 = 0x8;
		public static final int AV1Level3 = 0x10;
		public static final int AV1Level31 = 0x20;
		public static final int AV1Level32 = 0x40;
		public static final int AV1Level33 = 0x80;
		public static final int AV1Level4 = 0x100;
		public static final int AV1Level41 = 0x200;
		public static final int AV1Level42 = 0x400;
		public static final int AV1Level43 = 0x800;
		public static final int AV1Level5 = 0x1000;
		public static final int AV1Level51 = 0x2000;
		public static final int AV1Level52 = 0x4000;

		// HEVC profiles
		public static final int HEVCProfileMain = 0x01;
		public static final int HEVCProfileMain10 = 0x02;
		public static final int HEVCProfileMain10HDR10 = 0x1000;
		public static final int HEVCProfileMainStill = 0x04;

		// HEVC levels
		public static final int HEVCMainTierLevel1 = 0x1;
		public static final int HEVCMainTierLevel2 = 0x4;
		public static final int HEVCMainTierLevel21 = 0x10;
		public static final int HEVCMainTierLevel3 = 0x40;
		public static final int HEVCMainTierLevel31 = 0x100;
		public static final int HEVCMainTierLevel4 = 0x400;
		public static final int HEVCMainTierLevel41 = 0x1000;
		public static final int HEVCMainTierLevel5 = 0x4000;
		public static final int HEVCMainTierLevel51 = 0x10000;
		public static final int HEVCMainTierLevel52 = 0x40000;
		public static final int HEVCMainTierLevel6 = 0x100000;
		public static final int HEVCMainTierLevel61 = 0x400000;
		public static final int HEVCMainTierLevel62 = 0x1000000;
		public static final int HEVCHighTierLevel1 = 0x2;
		public static final int HEVCHighTierLevel2 = 0x8;
		public static final int HEVCHighTierLevel21 = 0x20;
		public static final int HEVCHighTierLevel3 = 0x80;
		public static final int HEVCHighTierLevel31 = 0x200;
		public static final int HEVCHighTierLevel4 = 0x800;
		public static final int HEVCHighTierLevel41 = 0x2000;
		public static final int HEVCHighTierLevel5 = 0x8000;
		public static final int HEVCHighTierLevel51 = 0x20000;
		public static final int HEVCHighTierLevel52 = 0x80000;
		public static final int HEVCHighTierLevel6 = 0x200000;
		public static final int HEVCHighTierLevel61 = 0x800000;
		public static final int HEVCHighTierLevel62 = 0x2000000;

		// Dolby Vision
		public static final int DolbyVisionProfileDvheStn = 0x20;
		public static final int DolbyVisionLevelUhd60 = 0x100;

		// AAC profiles
		public static final int AACObjectMain = 1;
		public static final int AACObjectLC = 2;
		public static final int AACObjectSSR = 3;
		public static final int AACObjectLTP = 4;
		public static final int AACObjectHE = 5;
		public static final int AACObjectScalable = 6;
		public static final int AACObjectERLC = 17;
		public static final int AACObjectERScalable = 20;
		public static final int AACObjectLD = 23;
		public static final int AACObjectHE_PS = 29;
		public static final int AACObjectELD = 39;
		public static final int AACObjectXHE = 42;
	}

	public static class VideoCapabilities {

		public int getWidthAlignment() {
			return 1;
		}

		public int getHeightAlignment() {
			return 1;
		}

		private static final int MAX_WIDTH = 4096;
		private static final int MAX_HEIGHT = 2304;
		private static final int MAX_RATE = 60;

		public Range<Integer> getSupportedWidths() {
			return Range.create(48, MAX_WIDTH);
		}

		public Range<Integer> getSupportedHeights() {
			return Range.create(48, MAX_HEIGHT);
		}

		public Range<Integer> getSupportedFrameRates() {
			return Range.create(0, MAX_RATE);
		}

		public Range<Double> getSupportedFrameRatesFor(int width, int height) {
			return Range.create(0., (double)MAX_RATE);
		}

		public Range<Double> getAchievableFrameRatesFor(int width, int height) {
			return getSupportedFrameRatesFor(width, height);
		}

		public Range<Integer> getBitrateRange() {
			return Range.create(1, 240000000);
		}

		public boolean isSizeSupported(int width, int height) {
			return getSupportedWidths().contains(width) && getSupportedHeights().contains(height);
		}

		public boolean areSizeAndRateSupported(int width, int height, double frameRate) {
			return isSizeSupported(width, height) && frameRate > 0 && frameRate <= MAX_RATE;
		}
	}

	public static class AudioCapabilities {

		public boolean isSampleRateSupported(int sampleRate) {
			return true;
		}

		public int getMaxInputChannelCount() {
			return 2;
		}
	}
}
