package android.atl.net.https;

import android.util.Log;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.net.HttpURLConnection;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.util.ArrayDeque;
import java.util.Collections;
import java.util.Deque;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentLinkedDeque;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.net.ssl.HttpsURLConnection;

/**
 * A large file's bytes, over two connections once one turns out to be too slow. The console lets a server send 256 KB for each
 * round trip and connection: 5 MB/s from 50 ms away, and a film in 4K can need 10.
 *
 * It begins as the connection's own stream. When its reader has waited for the network most of WATCHED_NS, the rest is fetched in
 * parts, two at a time. They are large, and there are no more than two, because a server can take many requests or connections for
 * an attack: one of TorBox's shut out a whole home after a minute with four connections and parts of 2 MB. After any failure the
 * server gets one connection, until the next start.
 *
 * The first connection goes on until the first part has shown that it helps. Where the home's own line is the limit, both share it:
 * the bytes that are wanted now would come at half the speed, and a film stop that one connection can play.
 */
final class PartsStream extends InputStream {
	private static final String TAG = "PartsStream";
	private static final Pattern CONTENT_RANGE = Pattern.compile("bytes (\\d+)-(\\d+)/(\\d+)");
	private static final int PART = 16 << 20;
	private static final int AT_ONCE = 2;
	private static final int KEPT = 3;               // parts that are there or on their way: 48 MB
	private static final long WORTH_IT = 64 << 20;   // so much has to be left
	private static final long WATCHED_NS = 3000000000L;   // a film begins with 1 s in ExoPlayer's buffer, so there is little time
	private static final long BEGINNING_NS = 1000000000L;   // of a connection: says little about its rate
	private static final long WATCHED_AGAIN_NS = 1000000000L;   // on a host where two were better: after a jump in a film
	private static final long COMPARED_NS = 2000000000L;
	private static final int COMPARED_WITHIN = 2500; // ms until the first connection comes to the first part, at its rate
	private static final long WATCHED_LATER_NS = 60000000000L;  // after a second connection that did not help
	private static final long FAST = 12 << 20;       // bytes in a second that are enough for any film

	static final ExecutorService threads = Executors.newCachedThreadPool(new ThreadFactory() {
		@Override
		public Thread newThread(Runnable task) {
			Thread thread = new Thread(task, TAG);
			thread.setDaemon(true);
			return thread;
		}
	});

	private static final Map<String, Long> helped = new ConcurrentHashMap<>();   // hosts where two were better: the rate of one
	private static final Set<String> failed = Collections.newSetFromMap(new ConcurrentHashMap<>());   // hosts that get one connection

	private final URL url;
	private final Map<String, String> headers;
	private final String version;
	private final HttpsURLConnection like;   // for its settings
	private final long end;

	private InputStream in;                  // of the only connection; null while the parts are read
	private long inEnd;                      // where the parts begin
	private long position;                   // in the file
	private volatile boolean closed;
	private final Deque<Part> parts = new ConcurrentLinkedDeque<>();
	private final ArrayDeque<byte[]> spare = new ArrayDeque<>();   // of parts that were read
	private long planned;                    // where the next part begins

	private long watchedNs, watchedSince, waited, read;   // for one connection
	private long lateSince, lateRead;        // a part of that time: a server can be fast at first and slow then
	private long rate;                       // its bytes in a ms, before there were two

	/** Where the answer of a connection begins in its file, and the file's size, if it goes to the end and any part can be asked for; or null. */
	static long[] range(HttpsURLConnection connection) throws IOException {
		int code = connection.getResponseCode();
		long start = 0;
		long total = connection.getContentLengthLong();
		if (code == HttpURLConnection.HTTP_PARTIAL) {
			Matcher range = CONTENT_RANGE.matcher(String.valueOf(connection.getHeaderField("Content-Range")));
			if (!range.matches())
				return null;
			start = Long.parseLong(range.group(1));
			total = Long.parseLong(range.group(3));
			if (Long.parseLong(range.group(2)) != total - 1)
				return null;
		} else if (code != HttpURLConnection.HTTP_OK || !"bytes".equals(connection.getHeaderField("Accept-Ranges"))) {
			return null;
		}
		return "GET".equals(connection.getRequestMethod()) && connection.getContentEncoding() == null ? new long[]{start, total} : null;
	}

	/** The stream `in` of a connection to url (before redirects), whose request had these headers: as it is, or a PartsStream. */
	static InputStream of(HttpsURLConnection connection, URL url, Map<String, String> headers, InputStream in) throws IOException {
		long[] range = range(connection);
		if (range == null || range[1] - range[0] < WORTH_IT || failed.contains(connection.getURL().getHost()))
			return in;
		return new PartsStream(connection, url, headers, in, range[0], range[1]);
	}

	/** Whether it still loads when nobody reads it. */
	boolean goesOn() {
		return !parts.isEmpty();
	}

	/** From any thread: what is read or waited for now fails, and it is not the server's fault. Its reader still has to close it. */
	void stop() {
		closed = true;
		for (Part part : parts)
			part.cancel();
	}

	private PartsStream(HttpsURLConnection connection, URL url, Map<String, String> headers, InputStream in, long start, long end) {
		like = connection;
		this.in = in;
		this.url = connection.getURL();
		this.headers = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
		this.headers.putAll(headers);
		if (!this.url.getHost().equals(url.getHost()))
			this.headers.remove("Authorization");   // OkHttp does so too
		this.headers.putIfAbsent("Accept-Encoding", "identity");
		this.end = inEnd = end;
		position = start;
		version = version(connection);
		Long before = helped.get(this.url.getHost());
		watchedNs = before != null ? WATCHED_AGAIN_NS : WATCHED_NS;
		rate = before != null ? before : 0;      // 1 s after a jump says little about the line
		watchFrom(System.nanoTime());
	}

	private static String version(HttpURLConnection connection) {
		String tag = connection.getHeaderField("ETag");
		return tag != null ? tag : connection.getHeaderField("Last-Modified");
	}

	/** A connection that brings the bytes from start to before end. */
	private HttpsURLConnection request(long start, long end) throws IOException {
		HttpsURLConnection c = Handler.open(url);
		c.setConnectTimeout(like.getConnectTimeout());
		c.setReadTimeout(like.getReadTimeout());
		c.setSSLSocketFactory(like.getSSLSocketFactory());
		c.setHostnameVerifier(like.getHostnameVerifier());
		c.setInstanceFollowRedirects(false);
		for (Map.Entry<String, String> header : headers.entrySet())
			c.setRequestProperty(header.getKey(), header.getValue());
		c.setRequestProperty("Range", "bytes=" + start + "-" + (end - 1));
		return c;
	}

	/** Its answer, if it is what was asked for. */
	private InputStream answer(HttpsURLConnection c, long start, long end) throws IOException {
		int code = c.getResponseCode();
		if (code != HttpURLConnection.HTTP_PARTIAL)
			throw new IOException("answer " + code);
		if (!("bytes " + start + "-" + (end - 1) + "/" + this.end).equals(c.getHeaderField("Content-Range")))
			throw new IOException("another range");
		if (version != null && !version.equals(version(c)))
			throw new IOException("another file");
		return c.getInputStream();
	}

	/** Bytes that are fetched on a thread of their own. All but `bytes` is guarded by this. */
	private final class Part implements Runnable {
		final long start;
		final byte[] bytes;
		private HttpsURLConnection connection;
		private int filled;
		private boolean over;   // complete, failed or cancelled
		private IOException failure;

		Part(long start, byte[] bytes) {
			this.start = start;
			this.bytes = bytes;
		}

		@Override
		public void run() {
			HttpsURLConnection c = null;
			IOException why = null;
			try {
				c = request(start, start + bytes.length);
				synchronized (this) {
					if (over)
						return;
					connection = c;
				}
				try (InputStream in = answer(c, start, start + bytes.length)) {
					for (int at = 0; at < bytes.length;) {
						int n = in.read(bytes, at, bytes.length - at);
						if (n < 0)
							throw new IOException("too short");
						at += n;
						synchronized (this) {
							if (over)
								return;
							filled = at;
							notifyAll();
						}
					}
				}
			} catch (IOException e) {
				why = e;
				if (c != null)
					c.disconnect();
			}
			synchronized (this) {
				if (why != null && !over)
					failed.add(url.getHost());
				connection = null;
				over = true;
				failure = why;
				notifyAll();
			}
		}

		synchronized void cancel() {
			if (!over && connection != null)
				connection.disconnect();
			over = true;
			notifyAll();
		}

		synchronized boolean isOver() {
			return over;
		}

		synchronized IOException failure() {
			return failure;
		}

		synchronized int filled() {
			return filled;
		}

		/** How many bytes are there from `at` on: waits for one. */
		synchronized int available(int at) throws IOException {
			try {
				while (filled <= at && !over)
					wait();
			} catch (InterruptedException e) {
				Thread.currentThread().interrupt();
				throw new InterruptedIOException();
			}
			if (filled <= at)
				throw failure != null ? failure : new IOException("closed");
			return filled - at;
		}
	}

	/** Asks for more parts, as far as they may be ahead. None after one that failed, which the reader has yet to come to. */
	private void plan() {
		int busy = in != null ? 1 : 0;
		for (Part part : parts) {
			if (part.failure() != null)
				return;
			busy += part.isOver() ? 0 : 1;
		}
		for (; busy < AT_ONCE && parts.size() < KEPT && planned < end; busy++) {
			byte[] bytes = end - planned < PART ? new byte[(int)(end - planned)] : spare.isEmpty() ? new byte[PART] : spare.remove();
			Part part = new Part(planned, bytes);
			planned += bytes.length;
			parts.add(part);
			if (closed)                      // stop() may not have seen it
				part.cancel();
			threads.execute(part);
		}
	}

	private void cancelParts() {
		for (Part part : parts)
			part.cancel();
		parts.clear();
	}

	private void watchFrom(long now) {
		watchedSince = now;
		lateSince = now + BEGINNING_NS;
		waited = read = lateRead = 0;
	}

	/** Whether the only connection is too slow. */
	private void watch(long now) {
		long time = now - watchedSince;
		if (now < lateSince) {
			lateRead = read;
		} else if (now - lateSince >= COMPARED_NS && watchedNs != WATCHED_AGAIN_NS) {   // the rate that is remembered stays
			rate = (read - lateRead) / ((now - lateSince) / 1000000);
			lateSince = now;
			lateRead = read;
		}
		if (time < watchedNs)
			return;
		if (waited > time / 5 * 4 && read / (time / 1000000) * 1000 < FAST && end - position >= WORTH_IT) {
			Log.i(TAG, "one connection brought " + (read >> 10) + " KB in " + time / 1000000 + " ms: " + AT_ONCE + " from here");
			inEnd = planned = position + Math.max(PART / 4, Math.min(rate * COMPARED_WITHIN, PART));
			plan();
		}
		watchFrom(now);
	}

	/** Whether the first part helps, while the first connection goes on to where it begins. */
	private void compare(long now) {
		Part part = parts.element();
		int filled = part.filled();
		long time = now - watchedSince;
		if (part.failure() != null) {
			giveUp(part.failure());
		} else if (filled == 0) {
			if (position == inEnd) {
				Log.i(TAG, "a part had no answer in time: one connection from here");
				stayWithFirst();
				watchedNs = WATCHED_LATER_NS;
			}
			watchFrom(now);
		} else if (!part.isOver() && time >= COMPARED_NS && waited > time / 5 * 4 && (read + filled) / (time / 1000000) < rate / 4 * 5) {
			Log.i(TAG, AT_ONCE + " connections brought " + ((read + filled) >> 10) + " KB in " + time / 1000000 + " ms: one from here");
			stayWithFirst();
			watchedNs = watchedNs == WATCHED_AGAIN_NS ? WATCHED_NS : WATCHED_LATER_NS;   // the server can be slower than before
			watchFrom(now);
		}
	}

	private void stayWithFirst() {
		cancelParts();
		inEnd = end;
	}

	private int readParts(byte[] to, int offset, int count) throws IOException {
		Part part = parts.element();
		int at = (int)(position - part.start);
		int n = Math.min(part.available(at), count);
		System.arraycopy(part.bytes, at, to, offset, n);
		position += n;
		if (at + n == part.bytes.length) {
			parts.remove();
			if (part.bytes.length == PART)
				spare.add(part.bytes);
		}
		plan();
		return n;
	}

	@Override
	public int read(byte[] to, int offset, int count) throws IOException {
		if (closed)
			throw new IOException("closed");
		if (count == 0)
			return 0;
		if (position == end)
			return -1;
		if (position == inEnd && in != null) {
			helped.put(url.getHost(), rate);
			endOne();
		}
		try {
			return in != null ? readOne(to, offset, count) : readParts(to, offset, count);
		} catch (IOException e) {
			boolean stopped = e instanceof InterruptedIOException && !(e instanceof SocketTimeoutException);   // OkHttp takes the thread's mark away
			if (closed || inEnd == end || stopped || Thread.currentThread().isInterrupted())
				throw e;
			goOnWithOne(e);
			return readOne(to, offset, count);
		}
	}

	private int readOne(byte[] to, int offset, int count) throws IOException {
		long before = System.nanoTime();
		int n = in.read(to, offset, (int)Math.min(count, inEnd - position));
		long now = System.nanoTime();
		if (n > 0)
			position += n;
		waited += now - before;
		read += n;
		if (inEnd != end)
			compare(now);
		else if (!failed.contains(url.getHost()))
			watch(now);
		return n;
	}

	/** No more parts from this server. */
	private void giveUp(IOException why) {
		boolean ours = why.getClass() == IOException.class;   // the message of others can have an address
		Log.w(TAG, "a part failed (" + (ours ? why.getMessage() : why.getClass().getSimpleName()) + "): one connection from here");
		failed.add(url.getHost());
		stayWithFirst();
	}

	/** After a failure that the reader came to. */
	private void goOnWithOne(IOException why) throws IOException {
		giveUp(why);
		if (in != null)
			endOne();
		HttpsURLConnection c = request(position, end);
		try {
			in = answer(c, position, end);
		} catch (IOException e) {
			c.disconnect();
			closed = true;
			throw e;
		}
	}

	private void endOne() throws IOException {
		in.close();
		in = null;
	}

	@Override
	public int read() throws IOException {
		byte[] one = new byte[1];
		return read(one, 0, 1) < 0 ? -1 : one[0] & 255;
	}

	@Override
	public int available() throws IOException {
		return in != null ? in.available() : 0;
	}

	@Override
	public void close() throws IOException {
		closed = true;
		cancelParts();
		if (in != null)
			endOne();
	}
}
