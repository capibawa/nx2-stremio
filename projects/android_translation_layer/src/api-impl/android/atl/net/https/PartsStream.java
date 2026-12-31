package android.atl.net.https;

import android.util.Log;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.net.HttpURLConnection;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.util.ArrayDeque;
import java.util.Map;
import java.util.TreeMap;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.net.ssl.HttpsURLConnection;

/**
 * A large file's bytes, over three connections once one turns out to be too slow. The console lets a server send 256 KB for each
 * round trip and connection: 5 MB/s from 50 ms away, and a film in 4K can need 10.
 *
 * It begins as the connection's own stream. When its reader has waited for the network most of WATCHED_NS, the rest is fetched in
 * parts, three at a time. They are large, and there are no more than that, because a server can take many requests or connections for
 * an attack: one of TorBox's shut out a whole home after a minute with four connections and parts of 2 MB.
 *
 * When a part fails, whatever the reason, its host gets one connection less than there were when it was asked for, until the next
 * start: servers refuse in different ways, and parts that fail together tell no more than one. The rest of it is asked for again, at
 * once if the reader waits for it, else when a connection is free. A host with one left gets a single request for all that follows,
 * and no more parts.
 *
 * The first connection goes on until the parts have shown that they help. Where the home's own line is the limit, all share it: the
 * bytes that are wanted now would come at a third of the speed, and a film stop that one connection can play.
 */
final class PartsStream extends InputStream {
	private static final String TAG = "PartsStream";
	private static final Pattern CONTENT_RANGE = Pattern.compile("bytes (\\d+)-(\\d+)/(\\d+)");
	private static final int PART = 16 << 20;
	private static final int AT_ONCE = 3;
	private static final int KEPT = 4;               // parts that are there or on their way: 64 MB
	private static final long WORTH_IT = 64 << 20;   // so much has to be left
	private static final long WATCHED_NS = 3000000000L;   // a film begins with 1 s in ExoPlayer's buffer, so there is little time
	private static final long BEGINNING_NS = 1000000000L;   // of a connection: says little about its rate
	private static final long WATCHED_AGAIN_NS = 1000000000L;   // on a host where more were better: after a jump in a film
	private static final long COMPARED_NS = 2000000000L;
	private static final int COMPARED_WITHIN = 2500; // ms until the first connection comes to the first part, at its rate
	private static final long WATCHED_LATER_NS = 60000000000L;  // after more connections that did not help
	private static final long FAST = 12 << 20;       // bytes in a second that are enough for any film

	static final ExecutorService threads = Executors.newCachedThreadPool(new ThreadFactory() {
		@Override
		public Thread newThread(Runnable task) {
			Thread thread = new Thread(task, TAG);
			thread.setDaemon(true);
			return thread;
		}
	});

	/** What is said here has no address in it, unlike the messages of others: it may be in the log. */
	private static final class Unusable extends IOException {
		Unusable(String why) {
			super(why);
		}
	}

	private static final Map<String, Long> helped = new ConcurrentHashMap<>();   // hosts where more were better: the rate of one
	private static final Map<String, Integer> fewer = new ConcurrentHashMap<>();   // hosts where parts failed: the connections they get

	private final URL url;
	private final Map<String, String> headers;
	private final String version;
	private final HttpsURLConnection like;   // for its settings
	private final long end;

	private volatile InputStream in;         // of the only connection; null while the parts are read
	private long inEnd;                      // where the parts begin
	private long position;                   // in the file
	private volatile boolean closed;
	private final ArrayDeque<Part> parts = new ArrayDeque<>();     // guarded by this, as the next two
	private final ArrayDeque<byte[]> spare = new ArrayDeque<>();   // of parts that were read
	private long planned;                    // where the next part begins

	private long watchedNs, watchedSince, waited, read;   // for one connection
	private long lateSince, lateRead;        // a part of that time: a server can be fast at first and slow then
	private long rate;                       // its bytes in a ms, before there were more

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
		if (range == null || range[1] - range[0] < WORTH_IT || connections(connection.getURL().getHost()) == 1)
			return in;
		return new PartsStream(connection, url, headers, in, range[0], range[1]);
	}

	private static int connections(String host) {
		Integer left = fewer.get(host);
		return left != null ? left : AT_ONCE;
	}

	/** Whether it still loads when nobody reads it. */
	synchronized boolean goesOn() {
		return !parts.isEmpty();
	}

	/** From any thread: what is read or waited for now fails, and it is not the server's fault. Its reader still has to close it. */
	synchronized void stop() {
		closed = true;
		for (Part part : parts)
			part.cancel();
		notifyAll();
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
			throw new Unusable("answer " + code);
		if (!("bytes " + start + "-" + (end - 1) + "/" + this.end).equals(c.getHeaderField("Content-Range")))
			throw new Unusable("another range");
		if (version != null && !version.equals(version(c)))
			throw new Unusable("another file");
		return c.getInputStream();
	}

	/** Bytes that are fetched on a thread of their own. All but `bytes` is guarded by the stream. */
	private final class Part implements Runnable {
		final long start;
		final byte[] bytes;
		private HttpsURLConnection connection;
		private int filled;
		private boolean loading;   // else complete, failed or cancelled
		private int among;         // so many connections, when it was asked for

		Part(long start, byte[] bytes) {
			this.start = start;
			this.bytes = bytes;
		}

		/** Asks for what is missing. */
		void load(int atOnce) {
			among = atOnce;
			loading = true;
			threads.execute(this);
		}

		@Override
		public void run() {
			HttpsURLConnection c = null;
			IOException why = null;
			long end = start + bytes.length;
			try {
				c = request(start + filled, end);
				synchronized (PartsStream.this) {
					if (!loading)
						return;
					connection = c;
				}
				try (InputStream in = answer(c, start + filled, end)) {
					while (filled < bytes.length) {
						int n = in.read(bytes, filled, bytes.length - filled);
						if (n < 0)
							throw new Unusable("too short");
						synchronized (PartsStream.this) {
							if (!loading)
								return;
							filled += n;
							if (this == parts.peek())
								PartsStream.this.notifyAll();
						}
					}
				}
			} catch (IOException e) {
				why = e;
				if (c != null)
					c.disconnect();
			}
			synchronized (PartsStream.this) {
				if (!loading)
					return;
				loading = false;
				connection = null;
				if (why != null)
					atMost(among - 1, why);
				plan();
				PartsStream.this.notifyAll();
			}
		}

		boolean failed() {
			return !loading && filled < bytes.length;
		}

		void cancel() {
			if (loading && connection != null)
				connection.disconnect();
			loading = false;
		}
	}

	/** Asks for what failed and for more parts, as far as they may be ahead. */
	private synchronized void plan() {
		int atOnce = connections(url.getHost());
		if (closed || atOnce == 1)
			return;
		int busy = in != null ? 1 : 0;
		for (Part part : parts)
			busy += part.loading ? 1 : 0;
		if (in == null && !parts.isEmpty() && parts.element().failed()) {   // what is wanted now goes before what is wanted last
			for (; busy >= atOnce; busy--)
				planned = cancelLast();
		}
		for (Part part : parts) {
			if (busy < atOnce && part.failed()) {
				part.load(atOnce);
				busy++;
			}
		}
		for (; busy < atOnce && parts.size() < KEPT && planned < end; busy++) {
			byte[] bytes = end - planned < PART ? new byte[(int)(end - planned)] : spare.isEmpty() ? new byte[PART] : spare.remove();
			Part part = new Part(planned, bytes);
			planned += bytes.length;
			parts.add(part);
			part.load(atOnce);
		}
	}

	/** Drops the parts from the last that loads on, and says where they began. */
	private long cancelLast() {
		Part last;
		boolean loaded;
		do {
			last = parts.removeLast();
			loaded = last.loading;
			last.cancel();
		} while (!loaded);
		return last.start;
	}

	private synchronized void cancelParts() {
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
	private synchronized void watch(long now) {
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
			Log.i(TAG, "one connection brought " + (read >> 10) + " KB in " + time / 1000000 + " ms: " + connections(url.getHost()) + " from here");
			inEnd = planned = position + Math.max(PART / 4, Math.min(rate * COMPARED_WITHIN, PART));
			plan();
		}
		watchFrom(now);
	}

	/** Whether the parts help, while the first connection goes on to where they begin. */
	private synchronized void compare(long now) {
		int atOnce = connections(url.getHost());
		if (atOnce == 1) {
			stayWithFirst();
			return;
		}
		Part part = parts.element();
		int filled = 0;
		for (Part each : parts)
			filled += each.filled;
		long time = now - watchedSince;
		if (filled == 0 || part.loading && part.filled == 0) {
			if (position == inEnd) {
				Log.i(TAG, "the parts had no answer in time: one connection from here");
				stayWithFirst();
				watchedNs = WATCHED_LATER_NS;
			}
			watchFrom(now);
		} else if (part.filled < part.bytes.length && time >= COMPARED_NS && waited > time / 5 * 4 && (read + filled) / (time / 1000000) < rate / 4 * 5) {
			Log.i(TAG, atOnce + " connections brought " + ((read + filled) >> 10) + " KB in " + time / 1000000 + " ms: one from here");
			stayWithFirst();
			watchedNs = watchedNs == WATCHED_AGAIN_NS ? WATCHED_NS : WATCHED_LATER_NS;   // the server can be slower than before
			watchFrom(now);
		}
	}

	private void stayWithFirst() {
		cancelParts();
		inEnd = end;
	}

	/** Fails when no part will bring what comes next: the host has one connection left. */
	private synchronized int readParts(byte[] to, int offset, int count) throws IOException {
		plan();
		Part part = parts.peek();
		while (part == null || part.start + part.filled == position) {
			if (closed)
				throw new IOException("closed");
			if ((part == null || !part.loading) && connections(url.getHost()) == 1)
				throw new IOException("no more parts");
			try {
				wait();
			} catch (InterruptedException e) {
				Thread.currentThread().interrupt();
				throw new InterruptedIOException();
			}
		}
		int at = (int)(position - part.start);
		int n = Math.min(part.filled - at, count);
		System.arraycopy(part.bytes, at, to, offset, n);
		position += n;
		if (at + n == part.bytes.length) {
			parts.remove();
			if (part.bytes.length == PART)
				spare.add(part.bytes);
		}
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
			if (in != null)
				atMost(connections(url.getHost()) - 1, e);
			goOnWithOne();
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
		else if (connections(url.getHost()) > 1)
			watch(now);
		return n;
	}

	/** From here the host gets no more connections than this, after a failure. */
	private void atMost(int most, IOException why) {
		int left;
		synchronized (fewer) {
			left = Math.max(1, Math.min(most, connections(url.getHost())));
			fewer.put(url.getHost(), left);
		}
		Log.w(TAG, "a part failed (" + (why instanceof Unusable ? why.getMessage() : why.getClass().getSimpleName()) + "): " + left + " at once from here");
	}

	/** Asks for all that follows in one request: the host has one connection left, or the first one failed before the parts were reached. */
	private void goOnWithOne() throws IOException {
		stayWithFirst();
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
		watchFrom(System.nanoTime());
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
