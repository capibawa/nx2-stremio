package android.atl.net.https;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.ProtocolException;
import java.net.URL;
import java.security.Permission;
import java.security.Principal;
import java.security.cert.Certificate;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import javax.net.ssl.HostnameVerifier;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLPeerUnverifiedException;
import javax.net.ssl.SSLSocketFactory;

/** Android's connection, but for the stream that it gives (PartsStream). */
final class Connection extends HttpsURLConnection {
	private final HttpsURLConnection base;
	private final Map<String, String> headers = new LinkedHashMap<>();   // the base does not tell them once it is connected
	private InputStream in;

	Connection(URL url, HttpsURLConnection base) {
		super(url);
		this.base = base;
	}

	@Override
	public InputStream getInputStream() throws IOException {
		if (in == null)
			in = PartsStream.of(base, url, headers, base.getInputStream());
		return in;
	}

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

	@Override public void connect() throws IOException { base.connect(); }
	@Override public void disconnect() { base.disconnect(); }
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
	@Override public int getResponseCode() throws IOException { return base.getResponseCode(); }
	@Override public String getResponseMessage() throws IOException { return base.getResponseMessage(); }
	@Override public Permission getPermission() throws IOException { return base.getPermission(); }
	@Override public InputStream getErrorStream() { return base.getErrorStream(); }
	@Override public OutputStream getOutputStream() throws IOException { return base.getOutputStream(); }
	@Override public String getHeaderField(int n) { return base.getHeaderField(n); }
	@Override public String getHeaderField(String name) { return base.getHeaderField(name); }
	@Override public String getHeaderFieldKey(int n) { return base.getHeaderFieldKey(n); }
	@Override public long getHeaderFieldDate(String name, long otherwise) { return base.getHeaderFieldDate(name, otherwise); }
	@Override public int getHeaderFieldInt(String name, int otherwise) { return base.getHeaderFieldInt(name, otherwise); }
	@Override public long getHeaderFieldLong(String name, long otherwise) { return base.getHeaderFieldLong(name, otherwise); }
	@Override public Map<String, List<String>> getHeaderFields() { return base.getHeaderFields(); }
	@Override public void setConnectTimeout(int ms) { base.setConnectTimeout(ms); }
	@Override public int getConnectTimeout() { return base.getConnectTimeout(); }
	@Override public void setReadTimeout(int ms) { base.setReadTimeout(ms); }
	@Override public int getReadTimeout() { return base.getReadTimeout(); }
	@Override public URL getURL() { return base.getURL(); }
	@Override public int getContentLength() { return base.getContentLength(); }
	@Override public long getContentLengthLong() { return base.getContentLengthLong(); }
	@Override public String getContentType() { return base.getContentType(); }
	@Override public String getContentEncoding() { return base.getContentEncoding(); }
	@Override public long getExpiration() { return base.getExpiration(); }
	@Override public long getDate() { return base.getDate(); }
	@Override public long getLastModified() { return base.getLastModified(); }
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
