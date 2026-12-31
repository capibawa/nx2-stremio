package android.atl.net.https;

import android.atl.annotation.Export;
import android.util.Log;
import java.io.BufferedInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.TreeMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.net.ssl.HttpsURLConnection;

/**
 * Gives films on the internet to a player that has a network code of its own: VLC (vlc.c). It gets them from an address on this
 * machine, and so has what others get from Connection: PartsStream and Film.
 *
 * Only large files of servers that send any part of them go this way. For all else the player is sent to the real address. If
 * the server fails later, the answer ends too soon, and the player asks again.
 */
public final class FilmServer implements Runnable {
	private static final String TAG = "FilmServer";
	private static final Pattern RANGE = Pattern.compile("(?i)bytes=(\\d+)-");
	private static final int CONNECT_MS = 15000;
	private static final int READ_MS = 30000;
	private static final int LONGEST_LINE = 8192;

	private static FilmServer server;

	private final ServerSocket socket;
	private final String secret;                     // other programs could ask, too
	private int number;                              // of the last film
	private int told;                                // to the log

	/* Where the films are, by the folder that each has here. The one before can still play when the next is made. */
	private final Map<String, String> addresses = new LinkedHashMap<String, String>() {
		@Override
		protected boolean removeEldestEntry(Map.Entry<String, String> eldest) {
			return size() > 8;
		}
	};

	private FilmServer() throws IOException {
		socket = new ServerSocket(0, 8, InetAddress.getByAddress(new byte[]{127, 0, 0, 1}));
		byte[] random = new byte[16];
		new SecureRandom().nextBytes(random);
		StringBuilder hex = new StringBuilder();
		for (byte b : random)
			hex.append(String.format("%02x", b));
		secret = hex.toString();
	}

	/** Where a player finds what is at this address: the same one if it is not to go through here. */
	@Export
	public static synchronized String address(String address) {
		try {
			URL url = new URL(address);
			if (!"https".equals(url.getProtocol()) || url.getUserInfo() != null)
				return address;
			if (server == null) {
				FilmServer first = new FilmServer();
				Thread thread = new Thread(first, TAG);
				thread.setDaemon(true);
				thread.start();
				server = first;
			}
			return server.serve(address, url.getPath());
		} catch (IOException | RuntimeException e) {
			Log.w(TAG, "not used: " + e.getClass().getSimpleName());   // its message can have the address
			return address;
		}
	}

	private synchronized String serve(String address, String path) {
		if (!address.equals(addresses.get(folder(number))))
			addresses.put(folder(++number), address);
		/* players go by the end of the name */
		return "http://127.0.0.1:" + socket.getLocalPort() + folder(number) + path.substring(path.lastIndexOf('/') + 1);
	}

	private String folder(int number) {
		return "/" + secret + "/" + number + "/";
	}

	@Override
	public void run() {
		while (true) {
			final Socket player;
			try {
				player = socket.accept();
			} catch (IOException e) {
				Log.w(TAG, "it ended: " + e.getMessage());
				return;
			}
			Thread thread = new Thread(TAG) {
				@Override
				public void run() {
					answer(player);
				}
			};
			thread.setDaemon(true);
			thread.start();
		}
	}

	private static String line(InputStream in) throws IOException {
		StringBuilder line = new StringBuilder();
		for (int c; (c = in.read()) != '\n';) {
			if (c < 0 || line.length() == LONGEST_LINE)
				throw new IOException("no request");
			if (c != '\r')
				line.append((char)c);
		}
		return line.toString();
	}

	private static void say(OutputStream out, String... lines) throws IOException {
		out.write((String.join("\r\n", lines) + "\r\nConnection: close\r\n\r\n").getBytes(StandardCharsets.ISO_8859_1));
	}

	private void answer(Socket player) {
		Film.Reader reader = null;
		try (Socket closed = player) {
			InputStream in = new BufferedInputStream(player.getInputStream());
			OutputStream out = player.getOutputStream();
			String[] request = line(in).split(" ");
			Map<String, String> headers = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
			for (String line; !(line = line(in)).isEmpty();) {
				int colon = line.indexOf(':');
				if (colon > 0)
					headers.put(line.substring(0, colon), line.substring(colon + 1).trim());
			}
			String address;
			synchronized (this) {
				address = request.length == 3 ? addresses.get(request[1].substring(0, request[1].lastIndexOf('/') + 1)) : null;
			}
			if (address == null || !"GET".equals(request[0])) {
				say(out, "HTTP/1.1 404 Not Found", "Content-Length: 0");
				return;
			}
			Matcher range = RANGE.matcher(String.valueOf(headers.get("Range")));
			long at = range.lookingAt() ? Long.parseLong(range.group(1)) : 0;
			Film film = film(address, headers, at);
			if (film == null) {
				say(out, "HTTP/1.1 302 Found", "Location: " + address, "Content-Length: 0");
				return;
			}
			synchronized (this) {
				if (told != number)
					Log.i(TAG, "a film of " + (film.size() >> 20) + " MB");
				told = number;
			}
			if (at >= film.size()) {
				say(out, "HTTP/1.1 416 Range Not Satisfiable", "Content-Range: bytes */" + film.size(), "Content-Length: 0");
				return;
			}
			reader = film.new Reader(at);
			say(out, "HTTP/1.1 206 Partial Content", "Content-Type: application/octet-stream", "Accept-Ranges: bytes",
			    "Content-Range: bytes " + at + "-" + (film.size() - 1) + "/" + film.size(), "Content-Length: " + (film.size() - at));
			byte[] bytes = new byte[64 << 10];
			player.setSoTimeout(1);
			for (long left = film.size() - at; left > 0;) {
				if (reader.available() == 0 && isGone(in))
					break;                   // before the server is asked for what nobody wants
				int n = (int)Math.min(left, bytes.length);
				for (int have = 0; have < n;)   // it comes in small pieces, and each costs the player's connection the same
					have += reader.read(bytes, have, n - have);
				out.write(bytes, 0, n);
				left -= n;
			}
		} catch (IOException | RuntimeException e) {
			// the player is gone, or the server is: the player asks again when it finds the answer too short
		}
		if (reader != null)
			reader.close();
	}

	/** Whether the player closed its connection: it says nothing more on it otherwise. */
	private static boolean isGone(InputStream in) throws IOException {
		try {
			return in.read() < 0;
		} catch (SocketTimeoutException e) {
			return false;
		}
	}

	/** The film at this address; null if it is not for here. */
	private static Film film(String address, Map<String, String> headers, long at) {
		Map<String, String> passedOn = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
		for (String name : new String[]{"User-Agent", "Referer"}) {
			if (headers.get(name) != null)
				passedOn.put(name, headers.get(name));
		}
		try {
			URL url = new URL(address);
			Film film = Film.known(url, passedOn);
			if (film != null)
				return film;
			HttpsURLConnection connection = Handler.open(url);
			connection.setConnectTimeout(CONNECT_MS);
			connection.setReadTimeout(READ_MS);
			for (Map.Entry<String, String> header : passedOn.entrySet())
				connection.setRequestProperty(header.getKey(), header.getValue());
			connection.setRequestProperty("Accept-Encoding", "identity");
			connection.setRequestProperty("Range", "bytes=" + at + "-");
			film = Film.of(connection, url, passedOn);
			if (film == null) {
				Log.i(TAG, "the player goes on without: answer " + connection.getResponseCode() + ", or not large");
				connection.disconnect();
			}
			return film;
		} catch (IOException | RuntimeException e) {
			Log.w(TAG, "the player goes on without: " + e.getClass().getSimpleName());   // its message can have the address
			return null;
		}
	}
}
