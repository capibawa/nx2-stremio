package android.media;

import java.nio.ByteBuffer;
import java.util.HashMap;
import java.util.Map;

public class MediaFormat {

	private Map<String, Object> map = new HashMap<>();

	public static MediaFormat createVideoFormat(String mime, int width, int height) {
		MediaFormat format = new MediaFormat();

		format.setString("mime", mime);
		format.setInteger("width", width);
		format.setInteger("height", height);
		return format;
	}

	public static MediaFormat createAudioFormat(String mime, int sampleRate, int channelCount) {
		MediaFormat format = new MediaFormat();

		format.setString("mime", mime);
		format.setInteger("sample-rate", sampleRate);
		format.setInteger("channel-count", channelCount);
		return format;
	}

	public void setString(String key, String value) {
		map.put(key, value);
	}

	public void setInteger(String key, int value) {
		map.put(key, value);
	}

	public void setByteBuffer(String key, ByteBuffer value) {
		map.put(key, value);
	}

	public void setFloat(String key, float value) {
		map.put(key, value);
	}

	public ByteBuffer getByteBuffer(String name) {
		return (ByteBuffer)map.get(name);
	}

	public int getInteger(String name, int otherwise) {
		return containsKey(name) ? getInteger(name) : otherwise;
	}

	public int getInteger(String name) {
		return (int)map.get(name);
	}

	public boolean containsKey(String name) {
		return map.containsKey(name);
	}

	public String toString() {
		return map.toString();
	}

	public void setLong(String key, long value) {
		map.put(key, value);
	}

	public float getFloat(String name) {
		return (float)map.get(name);
	}

	public void setFeatureEnabled(String feature, boolean enabled) {
		setInteger("feature-" + feature, enabled ? 1 : 0);
	}

	public String getString(String name) {
		return (String)map.get(name);
	}

	public long getLong(String name) {
		return (long)map.get(name);
	}
}
