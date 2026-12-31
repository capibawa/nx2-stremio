package android.atl.net.https;

import android.util.Log;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.net.MalformedURLException;
import java.net.URL;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ThreadFactory;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.HttpsURLConnection;

/**
 * A film on a server. Players read it here and there, with a request for each place: before the first picture ExoPlayer sends five
 * and VLC nine, for its beginning and end in turns. A server can take seconds to answer each, and as long before that to say
 * where the film is.
 *
 * So what was loaded is kept for a while, and where the server sent the first request to is asked from then on. The requests are
 * answered on threads of their own, a little ahead of the player: they outlast one that gives up, as Stremio lets ExoPlayer do
 * when it has found subtitles.
 */
final class Film {
	private static final String TAG = "Film";
	static final long LARGE = 64 << 20;              // others are not worth it
	private static final int BLOCK = 1 << 20;
	private static final int BLOCKS = 64;            // kept, besides the film's first and last: fonts in it can be 40 MB
	private static final int AHEAD = BLOCK;          // loaded before the player asks
	private static final long KEPT_MS = 20000;       // when nobody uses it
	private static final long AGAIN_MS = 500;

	private static final ScheduledExecutorService later = Executors.newSingleThreadScheduledExecutor(new ThreadFactory() {
		@Override
		public Thread newThread(Runnable task) {
			Thread thread = new Thread(task, TAG);
			thread.setDaemon(true);
			return thread;
		}
	});

	private static volatile Film last;               // the one that was asked for last, while something of it is kept

	/* ExoPlayer follows the server to another address by itself, each time from the first: where it was sent to, and from where. */
	private static final Map<String, URL> sent = new LinkedHashMap<String, URL>() {
		@Override
		protected boolean removeEldestEntry(Map.Entry<String, URL> eldest) {
			return size() > 8;
		}
	};

	/** Bytes of the film that follow each other, all of one block. */
	private static final class Block {
		final byte[] bytes = new byte[BLOCK];
		int from, to;
	}

	private final URL url;                           // the first
	private final Set<String> addresses;             // that and those it led to
	private final Map<String, String> headers;       // of the player's request
	private final HttpsURLConnection first;          // for its settings and what the server said
	private final long start, size;                  // start: of what the first request brings
	private URL found;                               // where the server sent us

	private final LinkedHashMap<Long, Block> blocks = new LinkedHashMap<>(16, 0.75f, true);   // the one used last is the last
	private final ArrayDeque<Source> sources = new ArrayDeque<>();   // the one used last is the last
	private int readers;
	private int asked, requests;                     // by the player, and of the server
	private long answersMs;                          // how long the server took to answer all but the first

	private Film(URL url, Set<String> addresses, Map<String, String> headers, HttpsURLConnection first, long start, long size) {
		this.url = url;
		this.addresses = addresses;
		this.headers = headers;
		this.first = first;
		this.start = start;
		this.size = size;
		found = first.getURL();
	}

	/** What makes a request one for another file. */
	private static Map<String, String> telling(Map<String, String> headers) {
		Map<String, String> telling = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
		telling.putAll(headers);
		for (String name : new String[]{"Range", "User-Agent", "Accept-Encoding", "Icy-MetaData"})
			telling.remove(name);
		return telling;
	}

	/** The server sent a player on. */
	static synchronized void sent(URL from, String to) {
		try {
			sent.put(new URL(from, to).toString(), from);
		} catch (MalformedURLException e) {
			// the player will see
		}
	}

	/** The film at this address, if it was read just now; or null. */
	static synchronized Film known(URL url, Map<String, String> headers) {
		return last != null && last.addresses.contains(url.toString()) && telling(last.headers).equals(telling(headers)) ? last : null;
	}

	/** The film that this connection to url (before redirects) brings; null if it is none. */
	static Film of(HttpsURLConnection connection, URL url, Map<String, String> headers) throws IOException {
		long[] range = PartsStream.range(connection);
		if (range == null || range[1] < LARGE)
			return null;
		Map<String, String> ours = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
		ours.putAll(headers);
		Set<String> addresses = new HashSet<>();
		URL from = url;
		synchronized (Film.class) {
			for (URL before = url; before != null && addresses.add(before.toString()); before = sent.get(before.toString()))
				from = before;
		}
		Film film = new Film(from, addresses, ours, connection, range[0], range[1]);
		Source source = film.new Source(range[0]);
		source.connection = connection;
		source.in = PartsStream.of(connection, url, headers, connection.getInputStream());
		film.start(source);
		Film before;
		synchronized (Film.class) {
			before = last;
			last = film;
		}
		if (before != null)
			before.leave();
		return film;
	}

	/** What the connection brings that it was found with. */
	Reader firstReader() throws IOException {
		return new Reader(start);
	}

	long size() {
		return size;
	}

	/** Where it is. */
	synchronized URL address() {
		return found != null ? found : url;
	}

	/** What the server said of it. */
	Map<String, List<String>> fields() {
		return first.getHeaderFields();
	}

	/** A request to the server, and what it brings. All but `in` is guarded by the film. */
	private final class Source implements Runnable {
		private final long from;
		private HttpsURLConnection connection;
		private InputStream in;
		private long at;                         // what it brings next
		private long wanted;                     // it waits there
		private int users;
		private long left = System.nanoTime();   // by the last user
		private boolean answered, closed, over;
		private IOException failure;

		Source(long from) {
			this.from = at = from;
			wanted = from + AHEAD;
		}

		@Override
		public void run() {
			IOException why = null;
			try {
				if (in == null)
					request();
				synchronized (Film.this) {
					answered = true;
					Film.this.notifyAll();
				}
				byte[] bytes = new byte[64 << 10];
				while (isWanted()) {
					int n = in.read(bytes, 0, (int)Math.min(bytes.length, BLOCK - at % BLOCK));
					if (n <= 0)
						throw new IOException("too short");
					synchronized (Film.this) {
						keep(at, bytes, n);
						at += n;
						Film.this.notifyAll();
					}
				}
			} catch (IOException e) {
				why = e;
			} catch (RuntimeException | Error e) {   // of memory, for one: the player waits for this thread
				why = new IOException(e);
			}
			synchronized (Film.this) {
				if (why != null && !closed)
					Log.i(TAG, "a request ended after " + ((at - from) >> 10) + " KB: " + why.getClass().getSimpleName());   // its message can have the address
				failure = why;
				over = true;
				sources.remove(this);
				Film.this.notifyAll();
			}
			try {
				if (in != null)
					in.close();
			} catch (IOException | RuntimeException e) {
				// it is of no more use
			}
			if (connection != null)
				connection.disconnect();
		}

		/** Waits until it is. False: it ends. */
		private boolean isWanted() throws IOException {
			synchronized (Film.this) {
				while (!closed && at < size && at >= wanted) {
					if (users == 0 && System.nanoTime() - left >= KEPT_MS * 1000000)
						return false;
					await();
				}
				return !closed && at < size;
			}
		}

		void leave() {
			users--;
			left = System.nanoTime();
			closeSpare();
		}

		private void request() throws IOException {
			URL known;
			synchronized (Film.this) {
				known = found;
			}
			if (known != null) {
				try {
					request(known);
					return;
				} catch (IOException e) {        // such an address can be for a time only
					synchronized (Film.this) {
						if (closed)
							throw e;
						found = null;
					}
				}
			}
			request(url);
		}

		private void request(URL to) throws IOException {
			long began = System.nanoTime();
			HttpsURLConnection c = Handler.open(to);
			c.setConnectTimeout(first.getConnectTimeout());
			c.setReadTimeout(first.getReadTimeout());
			c.setSSLSocketFactory(first.getSSLSocketFactory());
			c.setHostnameVerifier(first.getHostnameVerifier());
			boolean moved = !to.getHost().equals(url.getHost());
			for (Map.Entry<String, String> header : headers.entrySet()) {
				if (!moved || !header.getKey().equalsIgnoreCase("Authorization"))   // OkHttp does so too
					c.setRequestProperty(header.getKey(), header.getValue());
			}
			c.setRequestProperty("Accept-Encoding", "identity");
			c.setRequestProperty("Range", "bytes=" + from + "-");
			synchronized (Film.this) {
				if (closed)
					throw new IOException("closed");
				connection = c;
			}
			boolean good = false;
			try {
				long[] range = PartsStream.range(c);
				if (range == null || range[0] != from || range[1] != size)
					throw new IOException("answer " + c.getResponseCode());
				in = PartsStream.of(c, url, headers, c.getInputStream());
				good = true;
			} finally {
				if (!good)
					c.disconnect();
			}
			synchronized (Film.this) {
				found = c.getURL();
				answersMs += (System.nanoTime() - began) / 1000000;
			}
		}

		void close() {
			closed = true;
			sources.remove(this);
			if (in instanceof PartsStream)
				((PartsStream)in).stop();
			disconnect();
			Film.this.notifyAll();
		}

		/** Ends a wait for the server. Again until it has: OkHttp does nothing while it connects, and may ask another of the server's addresses then. */
		private void disconnect() {
			if (over || connection == null)
				return;
			connection.disconnect();
			later.schedule(new Runnable() {
				@Override
				public void run() {
					synchronized (Film.this) {
						disconnect();
					}
				}
			}, AGAIN_MS, TimeUnit.MILLISECONDS);
		}
	}

	private synchronized Source start(Source source) {
		closeSpare();
		sources.add(source);
		requests++;
		PartsStream.threads.execute(source);
		return source;
	}

	/**
	 * Some servers take many connections for an attack. Of the requests that no player uses only the one that brought most stays:
	 * players look somewhere else and come back. None that loads parts, which would be in the way of what is wanted now.
	 */
	private void closeSpare() {
		Source most = null;
		for (Source source : new ArrayList<>(sources)) {
			if (source.users > 0)
				continue;
			if (source.in instanceof PartsStream && ((PartsStream)source.in).goesOn()) {
				source.close();
				continue;
			}
			Source less = most != null && most.at - most.from > source.at - source.from ? source : most;
			if (less != source)
				most = source;
			if (less != null)
				less.close();
		}
	}

	/** The request that is between these two places, this one if it is; null if none is. */
	private Source between(long from, long to, Source best) {
		Source found = null;
		for (Source source : sources) {
			if (source.at >= from && source.at <= to && (found == null || source == best))
				found = source;
		}
		return found;
	}

	/** For something to happen, but not for ever: what nobody uses ends. */
	private void await() throws IOException {
		try {
			wait(KEPT_MS);
		} catch (InterruptedException e) {
			Thread.currentThread().interrupt();
			throw new InterruptedIOException();
		}
	}

	/** One of the player's requests. */
	final class Reader extends InputStream {
		private Source source;                   // that brings what follows
		private long at;
		private boolean closed;

		/** Fails if there is nothing from there on. */
		Reader(long at) throws IOException {
			if (at >= size)
				throw new IOException("after its end");
			this.at = at;
			synchronized (Film.this) {
				readers++;
				asked++;
				boolean good = false;
				try {
					while (!isKept(at) && !ask().answered)
						await();
					good = true;
				} finally {
					if (!good)
						close();
				}
			}
		}

		/** For what comes next, which is not there. */
		private Source ask() throws IOException {
			if (source != null && source.failure != null && source.at == at && source.from == at)
				throw new IOException(source.failure);   // else it brought something: servers end a request that has waited for long, as in a pause
			Source other = between(at - AHEAD, at, source);
			use(other != null ? other : start(new Source(at)));
			return source;
		}

		private void use(Source other) {
			if (other != source) {
				other.users++;
				if (source != null)
					source.leave();
				source = other;
			}
			sources.remove(source);
			sources.add(source);
			if (source.wanted < at + AHEAD) {
				source.wanted = at + AHEAD;
				Film.this.notifyAll();
			}
		}

		/** Waits for one byte. */
		@Override
		public int read(byte[] to, int offset, int count) throws IOException {
			synchronized (Film.this) {
				if (count == 0)
					return 0;
				if (at == size)
					return -1;
				while (true) {
					if (closed)
						throw new IOException("closed");
					int n = kept(at, to, offset, count);
					if (n > 0) {
						at += n;
						Source next = between(at, at + AHEAD, source);
						if (next != null)
							use(next);
						return n;
					}
					ask();
					await();
				}
			}
		}

		@Override
		public int read() throws IOException {
			byte[] one = new byte[1];
			return read(one, 0, 1) < 0 ? -1 : one[0] & 255;
		}

		@Override
		public int available() {
			synchronized (Film.this) {
				return isKept(at) ? blocks.get(at / BLOCK).to - (int)(at % BLOCK) : 0;
			}
		}

		@Override
		public void close() {
			synchronized (Film.this) {
				if (closed)
					return;
				closed = true;
				if (source != null)
					source.leave();
				Film.this.notifyAll();
				readers--;
				leave();
			}
		}
	}

	private boolean isKept(long at) {
		Block block = blocks.get(at / BLOCK);
		return block != null && at % BLOCK >= block.from && at % BLOCK < block.to;
	}

	private int kept(long at, byte[] to, int offset, int count) {
		if (!isKept(at))
			return 0;
		Block block = blocks.get(at / BLOCK);
		int in = (int)(at % BLOCK);
		int n = Math.min(count, block.to - in);
		System.arraycopy(block.bytes, in, to, offset, n);
		return n;
	}

	private void keep(long at, byte[] from, int n) {
		Block block = blocks.get(at / BLOCK);
		int in = (int)(at % BLOCK);
		if (block == null) {
			block = blocks.size() < BLOCKS + 2 ? new Block() : oldest();
			block.from = block.to = in;
			blocks.put(at / BLOCK, block);
		}
		System.arraycopy(from, 0, block.bytes, in, n);
		boolean touch = in <= block.to && in + n >= block.from;
		block.from = touch ? Math.min(block.from, in) : in;
		block.to = touch ? Math.max(block.to, in + n) : in + n;
	}

	/** The block to use again. The first and the last, to which players return, stay. */
	private Block oldest() {
		Iterator<Map.Entry<Long, Block>> all = blocks.entrySet().iterator();
		while (true) {
			Map.Entry<Long, Block> entry = all.next();
			if (entry.getKey() == 0 || entry.getKey() == (size - 1) / BLOCK)
				continue;
			all.remove();
			return entry.getValue();
		}
	}

	/** Nothing is kept of a film that nobody reads: at once if there is another, else after a while without a request. */
	private synchronized void leave() {
		if (readers > 0)
			return;
		if (last != this) {
			forget();
			return;
		}
		final int before = asked;
		later.schedule(new Runnable() {
			@Override
			public void run() {
				synchronized (Film.class) {
					synchronized (Film.this) {
						if (readers > 0 || asked != before || last != Film.this)
							return;
						last = null;
						forget();
					}
				}
			}
		}, KEPT_MS, TimeUnit.MILLISECONDS);
	}

	private void forget() {
		Log.i(TAG, "the player asked " + asked + " times, the server was asked " + requests + " times; all but the first took it " + answersMs + " ms");
		blocks.clear();
		for (Source source : new ArrayList<>(sources))
			source.close();
	}
}
