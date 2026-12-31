package android.media;

import android.os.Bundle;
import android.os.Handler;
import android.os.Process;
import android.view.Surface;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.Arrays;

/**
 * Decodes videos with the host's decoder and shows the pictures on a surface,
 * or without one gives them to the app (I420).
 *
 * All of the host's work is done by one thread of the codec's. It offers one
 * picture at a time: the host keeps what it decoded, and the picture last
 * received is the one that can be shown.
 */
public final class MediaCodec {
	public static final int BUFFER_FLAG_SYNC_FRAME = 1;
	public static final int BUFFER_FLAG_KEY_FRAME = 1;
	public static final int BUFFER_FLAG_CODEC_CONFIG = 2;
	public static final int BUFFER_FLAG_END_OF_STREAM = 4;

	public static final int CONFIGURE_FLAG_ENCODE = 1;
	public static final int INFO_TRY_AGAIN_LATER = -1;
	public static final int INFO_OUTPUT_FORMAT_CHANGED = -2;
	public static final int INFO_OUTPUT_BUFFERS_CHANGED = -3;
	public static final int CRYPTO_MODE_UNENCRYPTED = 0;
	public static final int CRYPTO_MODE_AES_CTR = 1;
	public static final int CRYPTO_MODE_AES_CBC = 2;
	public static final int VIDEO_SCALING_MODE_SCALE_TO_FIT = 1;
	public static final int VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING = 2;

	private static final int INPUT_BUFFERS = 4;
	private static final String[] COLOR_KEYS = {"color-range", "color-standard", "color-transfer"};
	/* how many packets the host is given before their pictures are taken, unless it asks for more: it keeps few, and refuses the rest */
	private static final int AHEAD = 4;

	private static class Input {
		int index;
		int size;
		long presentationTimeUs;
		int flags;
	}

	private final Object lock = new Object(); // of all below but the native calls, which are the worker's
	private Worker worker;
	private boolean running; // between start() and flush() (with a callback) or stop()
	private int generation; // another after every flush: callbacks on their way are void
	private Callback callback;
	private Handler callbackHandler;

	private int maxWidth;
	private int maxHeight;
	private final int[] colors = new int[COLOR_KEYS.length]; // what the container says, 0: nothing
	private int rotation;
	private MediaFormat outputFormat;
	private Surface surface;
	private boolean surfaceChanged;
	private ByteBuffer[] inputBuffers;
	private final ArrayDeque<Integer> freeInputs = new ArrayDeque<Integer>();
	private final ArrayDeque<Input> queuedInputs = new ArrayDeque<Input>();
	private boolean flushWanted;
	private boolean emptied; // by a flush, and nothing was queued since

	/* The one output: its number while it is with the app, or offered. */
	private int outputs;
	private boolean formatOffered;
	private BufferInfo offered; // not dequeued yet (without a callback)
	private boolean outputTaken; // a picture is offered, or with the app, or to be shown
	private boolean showWanted;
	private boolean dropWanted; // the host is to know that it was not shown
	private long showAtNs;
	private int showOnTime; // 1: it was given ahead of its time, -1: late, 0: "at once"
	private ByteBuffer outputBuffer; // the picture itself, without a surface
	private boolean ended;
	private String failure; // told by the next dequeue call

	private final MediaCodecInfo info;

	private MediaCodec(MediaCodecInfo info) {
		this.info = info;
	}

	public static MediaCodec createByCodecName(String name) throws IOException {
		for (MediaCodecInfo info : MediaCodecList.codecs) {
			if (info.getName().equals(name))
				return new MediaCodec(info);
		}
		throw new IOException("no codec " + name);
	}

	public static MediaCodec createDecoderByType(String type) throws IOException {
		for (MediaCodecInfo info : MediaCodecList.codecs) {
			if (info.getSupportedTypes()[0].equals(type))
				return new MediaCodec(info);
		}
		throw new IOException("no decoder for " + type);
	}

	public static MediaCodec createEncoderByType(String type) throws IOException {
		throw new IOException("no encoder for " + type);
	}

	public String getName() {
		return info.getName();
	}

	public MediaCodecInfo getCodecInfo() {
		return info;
	}

	public void setCallback(Callback callback) {
		setCallback(callback, null);
	}

	public void setCallback(Callback callback, Handler handler) {
		synchronized (lock) {
			this.callback = callback;
			callbackHandler = handler != null ? handler : new Handler();
		}
	}

	public void configure(MediaFormat format, Surface surface, MediaCrypto crypto, int flags) {
		if (crypto != null || (flags & CONFIGURE_FLAG_ENCODE) != 0)
			throw new IllegalArgumentException("only plain decoding is supported");
		int size = format.getInteger("max-input-size", 0);
		if (size <= 0) // the app leaves it to the codec: half of a picture, as key frames are at most
			size = Math.max(1 << 20, format.getInteger("width") * format.getInteger("height") * 3 / 4);
		synchronized (lock) {
			if (worker != null)
				throw new IllegalStateException("already configured");
			this.surface = surface;
			outputFormat = pictureFormat(new long[]{format.getInteger("width"), format.getInteger("height"), 0, 0, 0, 0}); // FFmpeg asks before the first picture
			maxWidth = Math.max(format.getInteger("width"), format.getInteger("max-width", 0));
			maxHeight = Math.max(format.getInteger("height"), format.getInteger("max-height", 0));
			for (int i = 0; i < COLOR_KEYS.length; i++)
				colors[i] = format.getInteger(COLOR_KEYS[i], 0);
			rotation = format.getInteger("rotation-degrees", 0);
			surfaceChanged = surface != null;
			inputBuffers = new ByteBuffer[INPUT_BUFFERS];
			for (int i = 0; i < INPUT_BUFFERS; i++)
				inputBuffers[i] = ByteBuffer.allocateDirect(size).order(ByteOrder.LITTLE_ENDIAN);
			worker = new Worker(concat(format.getByteBuffer("csd-0"), format.getByteBuffer("csd-1")));
			worker.start();
		}
	}

	/* picture: as native_receive() tells of it */
	private MediaFormat pictureFormat(long[] picture) {
		MediaFormat format = new MediaFormat();
		int width = (int)picture[0], height = (int)picture[1];

		format.setString("mime", "video/raw");
		format.setInteger("width", width);
		format.setInteger("height", height);
		for (int i = 0; i < COLOR_KEYS.length; i++) {
			if (picture[3 + i] != 0)
				format.setInteger(COLOR_KEYS[i], (int)picture[3 + i]);
		}
		if (surface == null) {
			format.setInteger("color-format", MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Planar);
			format.setInteger("stride", (width + 1) & ~1);
			format.setInteger("slice-height", (height + 1) & ~1);
		}
		return format;
	}

	private static ByteBuffer concat(ByteBuffer a, ByteBuffer b) {
		ByteBuffer both = ByteBuffer.allocateDirect((a != null ? a.remaining() : 0) + (b != null ? b.remaining() : 0));
		if (a != null)
			both.put(a.duplicate());
		if (b != null)
			both.put(b.duplicate());
		both.flip();
		return both;
	}

	public void start() {
		synchronized (lock) {
			if (worker == null)
				throw new IllegalStateException("not configured");
			resume();
		}
	}

	/* All input buffers are the codec's again: offers them. */
	private void resume() {
		running = true;
		freeInputs.clear();
		for (int i = 0; i < INPUT_BUFFERS; i++)
			offerInput(i);
		lock.notifyAll();
	}

	private void offerInput(final int index) {
		inputBuffers[index].clear();
		if (callback == null) {
			freeInputs.add(index);
			lock.notifyAll();
			return;
		}
		tell(new Runnable() {
			@Override
			public void run() {
				callback.onInputBufferAvailable(MediaCodec.this, index);
			}
		});
	}

	/* Runs a callback on its handler, unless there was a flush meanwhile. */
	private void tell(final Runnable what) {
		final int when = generation;
		callbackHandler.post(new Runnable() {
			@Override
			public void run() {
				synchronized (lock) {
					if (when != generation)
						return;
				}
				what.run();
			}
		});
	}

	private void forget() {
		generation++;
		running = false;
		queuedInputs.clear();
		freeInputs.clear();
		offered = null;
		outputTaken = false;
		showWanted = false;
		dropWanted = false;
		ended = false;
	}

	public void flush() {
		synchronized (lock) {
			forget();
			flushWanted = true;
			emptied = true;
			if (callback == null)
				resume();
			lock.notifyAll();
		}
	}

	public void stop() {
		release();
	}

	public void release() {
		Worker ending;
		synchronized (lock) {
			forget();
			ending = worker;
			worker = null;
			lock.notifyAll();
		}
		if (ending == null || ending == Thread.currentThread())
			return;
		boolean interrupted = false;
		while (ending.isAlive()) {
			try {
				ending.join();
			} catch (InterruptedException e) {
				interrupted = true;
			}
		}
		if (interrupted)
			Thread.currentThread().interrupt();
	}

	public void setOutputSurface(Surface surface) {
		if (surface == null)
			throw new IllegalArgumentException("no surface");
		synchronized (lock) {
			this.surface = surface;
			surfaceChanged = true;
			lock.notifyAll();
		}
	}

	public void setVideoScalingMode(int mode) {}

	public void setParameters(Bundle parameters) {}

	public MediaFormat getOutputFormat() {
		synchronized (lock) {
			return outputFormat;
		}
	}

	public MediaFormat getOutputFormat(int index) {
		return getOutputFormat();
	}

	public ByteBuffer[] getInputBuffers() {
		return inputBuffers;
	}

	public ByteBuffer getInputBuffer(int index) {
		return inputBuffers[index];
	}

	/* there is one, and its number is another for every picture: only for apps that show pictures on a surface */
	public ByteBuffer[] getOutputBuffers() {
		return new ByteBuffer[0];
	}

	/** null if pictures go to a surface */
	public ByteBuffer getOutputBuffer(int index) {
		synchronized (lock) {
			return outputTaken && index == outputs ? outputBuffer : null;
		}
	}

	/* Waits while there is nothing; negative: without an end. A flush ends the wait, as VLC relies on. */
	private boolean await(long untilNs, long timeoutUs) {
		long leftNs = untilNs - System.nanoTime();
		int before = generation;
		if (failure != null)
			throw new CodecException(failure);
		if (!running || (timeoutUs >= 0 && leftNs <= 0))
			return false;
		try {
			lock.wait(timeoutUs < 0 ? 0 : leftNs / 1000000 + 1);
		} catch (InterruptedException e) {
			Thread.currentThread().interrupt();
			return false;
		}
		if (generation != before)
			throw new IllegalStateException("flushed or released meanwhile");
		return true;
	}

	public int dequeueInputBuffer(long timeoutUs) {
		long until = System.nanoTime() + timeoutUs * 1000;
		synchronized (lock) {
			while (freeInputs.isEmpty()) {
				if (!await(until, timeoutUs))
					return INFO_TRY_AGAIN_LATER;
			}
			return freeInputs.poll();
		}
	}

	public void queueInputBuffer(int index, int offset, int size, long presentationTimeUs, int flags) {
		if (offset != 0) {
			ByteBuffer data = inputBuffers[index];
			data.limit(offset + size).position(offset);
			data.compact();
		}
		Input input = new Input();
		input.index = index;
		input.size = size;
		input.presentationTimeUs = presentationTimeUs;
		input.flags = flags;
		synchronized (lock) {
			if (!running)
				return;
			emptied = false;
			queuedInputs.add(input);
			lock.notifyAll();
		}
	}

	public int dequeueOutputBuffer(BufferInfo info, long timeoutUs) {
		long until = System.nanoTime() + timeoutUs * 1000;
		synchronized (lock) {
			while (offered == null && !formatOffered) {
				/* VLC's thread for pictures can come here just after another has flushed, which waits for this one before
				 * it queues anything: neither would go on, nor the app, which waits for both when the film is left. */
				if ((emptied && timeoutUs < 0) || !await(until, timeoutUs))
					return INFO_TRY_AGAIN_LATER;
			}
			if (formatOffered) {
				formatOffered = false;
				return INFO_OUTPUT_FORMAT_CHANGED;
			}
			info.set(offered.offset, offered.size, offered.presentationTimeUs, offered.flags);
			offered = null;
			return outputs;
		}
	}

	public void releaseOutputBuffer(int index, boolean render) {
		release(index, render, 0);
	}

	public void releaseOutputBuffer(int index, long renderTimestampNs) {
		release(index, true, renderTimestampNs);
	}

	private void release(int index, boolean render, long atNs) {
		synchronized (lock) {
			if (index != outputs || !outputTaken)
				return; // from before a flush
			/* VLC gives no time: it waits until a picture is due, and drops those that are late or from before the place
			 * it jumped to. Others drop pictures too, but show the first at once, whenever it is due. */
			boolean waits = callback == null;
			showWanted = render && surface != null;
			dropWanted = !render && surface != null && waits;
			showAtNs = atNs;
			showOnTime = atNs == 0 ? (waits ? 1 : 0) : atNs - System.nanoTime() > 0 ? 1 : -1;
			if (!showWanted && !dropWanted)
				outputTaken = false;
			lock.notifyAll();
		}
	}

	private class Worker extends Thread {
		private long decoder = -1;
		private long window;
		/* of native_receive() */
		private static final int NONE = 0;
		private static final int RECEIVED = 1;
		private static final int LATER = 2; // it waited for a while
		/* of native_send() */
		private static final int REFUSED = 1; // pictures are to be received first
		private static final int MORE = 2; // it works ahead, and takes the next one too

		private int sentAhead;
		private boolean mayHaveMore; // pictures
		private boolean draining;
		/* of the picture last received: width, height, its time, and what COLOR_KEYS are for (0: not known) */
		private final long[] picture = new long[3 + COLOR_KEYS.length];
		private final long[] told = new long[picture.length]; // of which the app knows the format
		private ByteBuffer plain; // it, for the app
		/* What the decoder is to know before the next packet. Apps give it with the format or in packets of its own;
		 * the host's decoder is opened with the first, and has the rest in front of a packet. */
		private ByteBuffer config;

		Worker(ByteBuffer config) {
			super("MediaCodec");
			this.config = config;
		}

		@Override
		public void run() {
			/* It shows the pictures: it cannot take turns with a decoder that needs the whole processor. */
			Process.setThreadPriority(Process.THREAD_PRIORITY_VIDEO);
			while (step())
				;
			native_close(decoder, window);
		}

		private void fail(final String why) {
			synchronized (lock) {
				if (worker != this)
					return;
				running = false;
				if (callback == null) {
					failure = why;
					lock.notifyAll();
					return;
				}
				tell(new Runnable() {
					@Override
					public void run() {
						callback.onError(MediaCodec.this, new CodecException(why));
					}
				});
			}
		}

		/* Does one thing, or waits for one; false at the end. */
		private boolean step() {
			Input input = null;
			Surface newSurface = null;
			boolean flush = false;
			boolean show = false;
			boolean drop = false;
			boolean receive = false;

			synchronized (lock) {
				if (worker != this)
					return false;
				long early = showWanted ? showAtNs - System.nanoTime() : 0;
				if (surfaceChanged) {
					surfaceChanged = false;
					newSurface = surface;
				} else if (flushWanted) {
					flushWanted = false;
					flush = true;
				} else if (showWanted && early < 1000000) {
					showWanted = false;
					show = true;
				} else if (dropWanted) {
					dropWanted = false;
					drop = true;
				} else if (running && !queuedInputs.isEmpty() && !draining && sentAhead < AHEAD) {
					input = queuedInputs.poll();
				} else if (running && !outputTaken && !ended && (mayHaveMore || draining)) {
					receive = true;
				} else {
					try {
						lock.wait(showWanted ? early / 1000000 : 0);
					} catch (InterruptedException e) {
						// nobody interrupts it: look again
					}
					return true;
				}
			}
			if (newSurface != null) {
				window = native_setSurface(window, newSurface);
			} else if (flush) {
				native_flush(decoder);
				sentAhead = 0;
				mayHaveMore = false;
				draining = false;
			} else if (show || drop) {
				if (show)
					native_show(decoder, window, showOnTime);
				else
					native_drop(decoder);
				synchronized (lock) {
					if (!flushWanted)
						outputTaken = false;
				}
			} else if (receive) {
				receive();
			} else {
				send(input);
			}
			return true;
		}

		private void send(Input input) {
			boolean taken = true;

			ByteBuffer data = inputBuffers[input.index].duplicate(); // after a flush the app has the buffer already
			data.position(0).limit(input.size);
			if ((input.flags & BUFFER_FLAG_CODEC_CONFIG) != 0) {
				config = concat(config, data);
			} else if (input.size > 0) {
				if (decoder < 0) {
					decoder = native_open(info.hostCodec, maxWidth, maxHeight, config, colors[0], colors[1], colors[2], rotation);
					config = null;
				}
				if (decoder < 0) {
					fail("the host's decoder does not open");
					return;
				}
				if (config != null)
					data = concat(config, data);
				int result = native_send(decoder, data, data.remaining(), input.presentationTimeUs);
				taken = result != REFUSED;
				if (taken) {
					if (result != MORE)
						sentAhead++;
					input.size = 0;
					config = null;
				}
				mayHaveMore = true;
			}
			if (taken && (input.flags & BUFFER_FLAG_END_OF_STREAM) != 0) {
				taken = native_send(decoder, null, 0, 0) != REFUSED;
				draining = taken;
				mayHaveMore = true;
			}
			if (!taken) { // again, after what there is to receive
				sentAhead = AHEAD;
				synchronized (lock) {
					if (!flushWanted && running)
						queuedInputs.addFirst(input);
				}
				return;
			}
			synchronized (lock) {
				if (!flushWanted && running)
					offerInput(input.index);
			}
		}

		private void receive() {
			final BufferInfo info = new BufferInfo();
			int result = native_receive(decoder, picture);
			boolean got = result == RECEIVED;

			mayHaveMore = result != NONE;
			/* LATER: it may need one more for its next picture. */
			sentAhead = mayHaveMore && sentAhead > 0 ? sentAhead - 1 : 0;
			if (!got && (!draining || result == LATER))
				return;
			ByteBuffer copy = null;
			if (got && surface == null) {
				copy = copyPicture();
				if (copy == null) {
					fail("the host's picture cannot be copied");
					return;
				}
			}
			synchronized (lock) {
				if (flushWanted || !running)
					return;
				told[2] = picture[2]; // the time is no part of the format
				if (got && !Arrays.equals(picture, told))
					offerFormat();
				ended = !got;
				outputTaken = got;
				outputBuffer = copy;
				info.set(0, copy != null ? copy.capacity() : got ? 1 : 0, got ? picture[2] : 0, got ? 0 : BUFFER_FLAG_END_OF_STREAM);
				final int index = ++outputs;
				if (callback == null) {
					offered = info;
					lock.notifyAll();
					return;
				}
				tell(new Runnable() {
					@Override
					public void run() {
						callback.onOutputBufferAvailable(MediaCodec.this, index, info);
					}
				});
			}
		}

		/* The buffer is the app's until it releases it, and the next picture comes after that. */
		private ByteBuffer copyPicture() {
			int stride = ((int)picture[0] + 1) & ~1;
			int rows = ((int)picture[1] + 1) & ~1;
			int size = stride * rows * 3 / 2;

			if (plain == null || plain.capacity() != size)
				plain = ByteBuffer.allocateDirect(size).order(ByteOrder.LITTLE_ENDIAN);
			plain.clear();
			return native_copy(decoder, plain, stride, rows) ? plain : null;
		}

		private void offerFormat() {
			final MediaFormat format = pictureFormat(picture);

			System.arraycopy(picture, 0, told, 0, told.length);
			outputFormat = format;
			if (callback == null) {
				formatOffered = true;
				return;
			}
			tell(new Runnable() {
				@Override
				public void run() {
					callback.onOutputFormatChanged(MediaCodec.this, format);
				}
			});
		}
	}

	static native boolean native_available();
	private static native long native_open(int codec, int width, int height, ByteBuffer csd, int range, int standard, int transfer, int degrees);
	private static native int native_send(long decoder, ByteBuffer data, int size, long presentationTimeUs);
	private static native int native_receive(long decoder, long[] picture);
	private static native void native_show(long decoder, long window, int onTime);
	private static native void native_drop(long decoder);
	private static native boolean native_copy(long decoder, ByteBuffer to, int stride, int rows);
	private static native void native_flush(long decoder);
	private static native long native_setSurface(long oldWindow, Surface surface);
	private static native void native_close(long decoder, long window);

	public abstract static class Callback {
		public abstract void onInputBufferAvailable(MediaCodec codec, int index);

		public abstract void onOutputBufferAvailable(MediaCodec codec, int index, BufferInfo info);

		public abstract void onError(MediaCodec codec, CodecException e);

		public abstract void onOutputFormatChanged(MediaCodec codec, MediaFormat format);
	}

	public static final class CodecException extends IllegalStateException {
		CodecException(String message) {
			super(message);
		}

		public String getDiagnosticInfo() {
			return getMessage();
		}

		public int getErrorCode() {
			return 0;
		}

		public boolean isRecoverable() {
			return false;
		}

		public boolean isTransient() {
			return false;
		}
	}

	public static final class CryptoInfo {
		public int numSubSamples;
		public int[] numBytesOfClearData;
		public int[] numBytesOfEncryptedData;
		public byte[] key;
		public byte[] iv;
		public int mode;

		public void set(int newNumSubSamples, int[] newNumBytesOfClearData, int[] newNumBytesOfEncryptedData, byte[] newKey, byte[] newIV, int newMode) {
			numSubSamples = newNumSubSamples;
			numBytesOfClearData = newNumBytesOfClearData;
			numBytesOfEncryptedData = newNumBytesOfEncryptedData;
			key = newKey;
			iv = newIV;
			mode = newMode;
		}

		public void setPattern(Pattern pattern) {}

		public static final class Pattern {
			private int blocksToEncrypt;
			private int blocksToSkip;

			public Pattern(int blocksToEncrypt, int blocksToSkip) {
				set(blocksToEncrypt, blocksToSkip);
			}

			public void set(int blocksToEncrypt, int blocksToSkip) {
				this.blocksToEncrypt = blocksToEncrypt;
				this.blocksToSkip = blocksToSkip;
			}

			public int getEncryptBlocks() {
				return blocksToEncrypt;
			}

			public int getSkipBlocks() {
				return blocksToSkip;
			}
		}
	}

	public static final class BufferInfo {
		public int offset;
		public int size;
		public long presentationTimeUs;
		public int flags;

		public void set(int newOffset, int newSize, long newTimeUs, int newFlags) {
			offset = newOffset;
			size = newSize;
			presentationTimeUs = newTimeUs;
			flags = newFlags;
		}
	}

	public interface OnFrameRenderedListener {
		void onFrameRendered(MediaCodec codec, long presentationTimeUs, long nanoTime);
	}

	public void setOnFrameRenderedListener(OnFrameRenderedListener listener, Handler handler) {}
}
