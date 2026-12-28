package android.atl.net.https;

import java.io.IOException;
import java.net.Proxy;
import java.net.URL;
import java.net.URLConnection;
import java.net.URLStreamHandler;
import javax.net.ssl.HttpsURLConnection;

/**
 * Connections for "https" addresses: java.net.URL finds this class through the property java.protocol.handler.pkgs
 * (Context.createApplication()). They are Android's, but for large files see PartsStream.
 */
public final class Handler extends URLStreamHandler {
	private static final URLStreamHandler ANDROIDS = androids();

	private static URLStreamHandler androids() {
		try {
			return (URLStreamHandler)Class.forName("com.android.okhttp.HttpsHandler").newInstance();   // as URL.java does
		} catch (ReflectiveOperationException e) {
			throw new AssertionError(e);
		}
	}

	/** Android's own connection. */
	static HttpsURLConnection open(URL url) throws IOException {
		return (HttpsURLConnection)new URL(null, url.toString(), ANDROIDS).openConnection();
	}

	@Override
	protected URLConnection openConnection(URL url) throws IOException {
		return new Connection(url, open(url));
	}

	@Override
	protected URLConnection openConnection(URL url, Proxy proxy) throws IOException {
		return new URL(null, url.toString(), ANDROIDS).openConnection(proxy);
	}

	@Override
	protected int getDefaultPort() {
		return 443;
	}
}
