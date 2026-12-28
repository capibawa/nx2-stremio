package android.security;

/** The app's own rules are not read: like an app that has none, it may use plain HTTP. */
public class NetworkSecurityPolicy {
	private static final NetworkSecurityPolicy INSTANCE = new NetworkSecurityPolicy();

	private NetworkSecurityPolicy() {}

	public static NetworkSecurityPolicy getInstance() {
		return INSTANCE;
	}

	public boolean isCleartextTrafficPermitted() {
		return true;
	}

	public boolean isCleartextTrafficPermitted(String hostname) {
		return true;
	}
}
