package android.atl.net.https;

import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.net.ProtocolException;
import java.net.URL;
import java.security.Permission;
import java.security.Principal;
import java.security.cert.Certificate;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.net.ssl.HostnameVerifier;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLPeerUnverifiedException;
import javax.net.ssl.SSLSocketFactory;

/** Android's connection, but for films: what they bring is a Film's, which may also answer in its place. */
final class Connection extends HttpsURLConnection {
	private static final Pattern RANGE = Pattern.compile("bytes=(\\d+)-");

	private final HttpsURLConnection base;
	private final Map<String, String> headers = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);   // the base does not tell them once it is connected
	private InputStream in;
	private boolean begun;
	private Map<String, List<String>> answer;        // of a film that is known; null: the base's
	private URL address;                             // of that film

	Connection(URL url, HttpsURLConnection base) {
		super(url);
		this.base = base;
	}

	/** Before the request: whether there is an answer without it. */
	private boolean answered() {
		if (begun)
			return answer != null;
		begun = true;
		String range = headers.get("Range");
		Matcher from = RANGE.matcher(String.valueOf(range));
		if (!"GET".equals(base.getRequestMethod()) || (range != null && !from.matches()))
			return false;
		Film film = Film.known(url, headers);
		if (film == null)
			return false;
		long at = range != null ? Long.parseLong(from.group(1)) : 0;
		try {
			in = film.new Reader(at);
		} catch (IOException e) {
			return false;                    // the base may do better, or tell why not
		}
		address = film.address();
		answer = new LinkedHashMap<>();
		answer.put(null, Collections.singletonList(range != null ? "HTTP/1.1 206 Partial Content" : "HTTP/1.1 200 OK"));
		for (Map.Entry<String, List<String>> field : film.fields().entrySet()) {
			if (field.getKey() != null && !field.getKey().equalsIgnoreCase("Content-Range") && !field.getKey().equalsIgnoreCase("Content-Length"))
				answer.put(field.getKey(), field.getValue());
		}
		answer.put("Content-Length", Collections.singletonList(String.valueOf(film.size() - at)));
		if (range != null)
			answer.put("Content-Range", Collections.singletonList("bytes " + at + "-" + (film.size() - 1) + "/" + film.size()));
		return true;
	}

	/** For a request to the server: not if the player gave up while the film was asked. */
	private HttpsURLConnection asked() throws IOException {
		if (Thread.currentThread().isInterrupted())
			throw new InterruptedIOException();
		return base;
	}

	@Override
	public InputStream getInputStream() throws IOException {
		if (in == null && !answered()) {
			InputStream plain = asked().getInputStream();
			Film film = Film.of(base, url, headers);
			in = film != null ? film.firstReader() : plain;
		}
		return in;
	}

	@Override
	public void connect() throws IOException {
		if (!answered())
			asked().connect();
	}

	@Override
	public void disconnect() {
		if (in instanceof Film.Reader)
			((Film.Reader)in).close();       // the film may go on with the base
		else
			base.disconnect();
	}

	@Override
	public int getResponseCode() throws IOException {
		if (answered())
			return answer.containsKey("Content-Range") ? HTTP_PARTIAL : HTTP_OK;
		int code = asked().getResponseCode();
		String to = code / 100 == 3 && "GET".equals(base.getRequestMethod()) ? base.getHeaderField("Location") : null;
		if (to != null)
			Film.sent(url, to);
		return code;
	}

	@Override
	public String getResponseMessage() throws IOException {
		return !answered() ? base.getResponseMessage() : answer.containsKey("Content-Range") ? "Partial Content" : "OK";
	}

	@Override
	public Map<String, List<String>> getHeaderFields() {
		return answered() ? Collections.unmodifiableMap(answer) : base.getHeaderFields();
	}

	@Override
	public String getHeaderField(String name) {
		if (!answered())
			return base.getHeaderField(name);
		for (Map.Entry<String, List<String>> field : answer.entrySet()) {
			if (name == null ? field.getKey() == null : name.equalsIgnoreCase(field.getKey()))
				return field.getValue().get(field.getValue().size() - 1);
		}
		return null;
	}

	@Override
	public String getHeaderField(int n) {
		if (!answered())
			return base.getHeaderField(n);
		return n < answer.size() ? new ArrayList<>(answer.values()).get(n).get(0) : null;
	}

	@Override
	public String getHeaderFieldKey(int n) {
		if (!answered())
			return base.getHeaderFieldKey(n);
		return n < answer.size() ? new ArrayList<>(answer.keySet()).get(n) : null;
	}

	@Override
	public URL getURL() {
		return answer != null ? address : base.getURL();
	}

	// URLConnection has the other ways to ask for a field.

	@Override
	public void setRequestProperty(String field, String value) {
		base.setRequestProperty(field, value);
		headers.put(field, value);
	}

	@Override
	public void addRequestProperty(String field, String value) {
		base.addRequestProperty(field, value);
		String before = headers.get(field);
		headers.put(field, before == null ? value : before + ", " + value);
	}

	// All others are the base's.

	@Override public boolean usingProxy() { return base.usingProxy(); }
	@Override public String getCipherSuite() { return base.getCipherSuite(); }
	@Override public Certificate[] getLocalCertificates() { return base.getLocalCertificates(); }
	@Override public Certificate[] getServerCertificates() throws SSLPeerUnverifiedException { return base.getServerCertificates(); }
	@Override public Principal getPeerPrincipal() throws SSLPeerUnverifiedException { return base.getPeerPrincipal(); }
	@Override public Principal getLocalPrincipal() { return base.getLocalPrincipal(); }
	@Override public void setHostnameVerifier(HostnameVerifier verifier) { base.setHostnameVerifier(verifier); }
	@Override public HostnameVerifier getHostnameVerifier() { return base.getHostnameVerifier(); }
	@Override public void setSSLSocketFactory(SSLSocketFactory factory) { base.setSSLSocketFactory(factory); }
	@Override public SSLSocketFactory getSSLSocketFactory() { return base.getSSLSocketFactory(); }
	@Override public void setFixedLengthStreamingMode(int length) { base.setFixedLengthStreamingMode(length); }
	@Override public void setFixedLengthStreamingMode(long length) { base.setFixedLengthStreamingMode(length); }
	@Override public void setChunkedStreamingMode(int length) { base.setChunkedStreamingMode(length); }
	@Override public void setInstanceFollowRedirects(boolean follow) { base.setInstanceFollowRedirects(follow); }
	@Override public boolean getInstanceFollowRedirects() { return base.getInstanceFollowRedirects(); }
	@Override public void setRequestMethod(String method) throws ProtocolException { base.setRequestMethod(method); }
	@Override public String getRequestMethod() { return base.getRequestMethod(); }
	@Override public Permission getPermission() throws IOException { return base.getPermission(); }
	@Override public InputStream getErrorStream() { return base.getErrorStream(); }
	@Override public OutputStream getOutputStream() throws IOException { return base.getOutputStream(); }
	@Override public void setConnectTimeout(int ms) { base.setConnectTimeout(ms); }
	@Override public int getConnectTimeout() { return base.getConnectTimeout(); }
	@Override public void setReadTimeout(int ms) { base.setReadTimeout(ms); }
	@Override public int getReadTimeout() { return base.getReadTimeout(); }
	@Override public Object getContent() throws IOException { return base.getContent(); }
	@Override public Object getContent(Class[] classes) throws IOException { return base.getContent(classes); }
	@Override public void setDoInput(boolean on) { base.setDoInput(on); }
	@Override public boolean getDoInput() { return base.getDoInput(); }
	@Override public void setDoOutput(boolean on) { base.setDoOutput(on); }
	@Override public boolean getDoOutput() { return base.getDoOutput(); }
	@Override public void setAllowUserInteraction(boolean on) { base.setAllowUserInteraction(on); }
	@Override public boolean getAllowUserInteraction() { return base.getAllowUserInteraction(); }
	@Override public void setUseCaches(boolean on) { base.setUseCaches(on); }
	@Override public boolean getUseCaches() { return base.getUseCaches(); }
	@Override public void setIfModifiedSince(long time) { base.setIfModifiedSince(time); }
	@Override public long getIfModifiedSince() { return base.getIfModifiedSince(); }
	@Override public void setDefaultUseCaches(boolean on) { base.setDefaultUseCaches(on); }
	@Override public boolean getDefaultUseCaches() { return base.getDefaultUseCaches(); }
	@Override public String getRequestProperty(String field) { return base.getRequestProperty(field); }
	@Override public Map<String, List<String>> getRequestProperties() { return base.getRequestProperties(); }
	@Override public String toString() { return base.toString(); }
}
