package android.media;

/** What the host decodes, in hardware where it can. For the rest apps have decoders of their own, or none. */
public class MediaCodecList {
	public static final int REGULAR_CODECS = 0;
	public static final int ALL_CODECS = 1;

	/* With the host's numbers (gxhost.h). VLC compares a video's profile with those a decoder names, and knows no
	 * number for HEVC's format range extensions (12 bits, 4:2:2, 4:4:4): it then decodes them itself, far too
	 * slowly for 4K. It only takes a decoder whose name begins with "OMX.LUMEVideoDecoder" for any profile. */
	static final MediaCodecInfo[] codecs = MediaCodec.native_available() ? new MediaCodecInfo[] {
		new MediaCodecInfo(0, "OMX.gx.h264.decode", "video/avc"),
		new MediaCodecInfo(1, "OMX.gx.vp9.decode", "video/x-vnd.on2.vp9"),
		new MediaCodecInfo(2, "OMX.gx.av1.decode", "video/av01"),
		new MediaCodecInfo(3, "OMX.gx.vp8.decode", "video/x-vnd.on2.vp8"),
		new MediaCodecInfo(4, "OMX.LUMEVideoDecoder.gx.hevc.decode", "video/hevc"),
		new MediaCodecInfo(4, "OMX.gx.dolby-vision.decode", "video/dolby-vision"),
		new MediaCodecInfo(5, "OMX.gx.mpeg4.decode", "video/mp4v-es"),
	} : new MediaCodecInfo[0];

	public MediaCodecList(int kind) {}

	public static int getCodecCount() {
		return codecs.length;
	}

	public static MediaCodecInfo getCodecInfoAt(int index) {
		return codecs[index];
	}

	public String findDecoderForFormat(MediaFormat format) {
		for (MediaCodecInfo info : codecs) {
			if (info.getSupportedTypes()[0].equals(format.getString("mime")))
				return info.getName();
		}
		return null;
	}

	public MediaCodecInfo[] getCodecInfos() {
		return codecs.clone();
	}
}
