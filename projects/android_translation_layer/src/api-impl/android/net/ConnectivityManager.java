package android.net;

import android.atl.annotation.Export;
import android.os.Handler;
import android.os.Looper;
import java.util.HashMap;
import java.util.Map;

class ProxyInfo {}

public class ConnectivityManager {

	public static class NetworkCallback {
		public void onAvailable(Network network) {}

		public void onCapabilitiesChanged(Network network, NetworkCapabilities capabilities) {}

		public void onLost(Network network) {}
	}

	/** what GLib tells of a change */
	private class Listener {
		final NetworkCallback callback;

		Listener(NetworkCallback callback) {
			this.callback = callback;
		}

		/** Android names the network's capabilities right after the network */
		@Export
		void networkChanged(boolean available) {
			Network network = getActiveNetwork();
			if (available) {
				callback.onAvailable(network);
				callback.onCapabilitiesChanged(network, getNetworkCapabilities(network));
			} else {
				callback.onLost(network);
			}
		}
	}

	public NetworkInfo getNetworkInfo(int networkType) {
		return new NetworkInfo(nativeGetNetworkAvailable());
	}

	public NetworkInfo getActiveNetworkInfo() {
		return new NetworkInfo(nativeGetNetworkAvailable());
	}

	/** what is registered, with GLib's number of it */
	private static final Map<NetworkCallback, Long> callbacks = new HashMap<>();

	public void registerNetworkCallback(NetworkRequest request, NetworkCallback callback) {
		registerDefaultNetworkCallback(callback);
	}

	public void registerDefaultNetworkCallback(NetworkCallback callback) {
		registerDefaultNetworkCallback(callback, new Handler(Looper.getMainLooper()));
	}

	public void registerDefaultNetworkCallback(final NetworkCallback callback, Handler handler) {
		final Listener listener = new Listener(callback);
		synchronized (callbacks) {
			callbacks.put(callback, nativeRegister(listener));
		}
		// Android tells of the network there is, not only of changes
		handler.post(new Runnable() {
			@Override
			public void run() {
				synchronized (callbacks) {
					if (!callbacks.containsKey(callback))
						return;
				}
				if (nativeGetNetworkAvailable())
					listener.networkChanged(true);
			}
		});
	}

	public void unregisterNetworkCallback(NetworkCallback callback) {
		synchronized (callbacks) {
			Long id = callbacks.remove(callback);
			if (id != null)
				nativeUnregister(id);
		}
	}

	private native long nativeRegister(Listener listener);
	private native void nativeUnregister(long id);

	public native boolean isActiveNetworkMetered();

	protected native boolean nativeGetNetworkAvailable();

	public NetworkInfo[] getAllNetworkInfo() {
		return new NetworkInfo[] {getActiveNetworkInfo()};
	}

	public Network getActiveNetwork() {
		return new Network();
	}

	public Network[] getAllNetworks() {
		return new Network[] {getActiveNetwork()};
	}

	public NetworkCapabilities getNetworkCapabilities(Network network) {
		// as in getActiveNetworkInfo, a null network means there is none to report on
		if (network == null || !nativeGetNetworkAvailable())
			return null;

		NetworkCapabilities capabilities = new NetworkCapabilities();
		capabilities.addCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET);

		if (!isActiveNetworkMetered())
			capabilities.addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED);

		capabilities.addTransportType(NetworkCapabilities.TRANSPORT_WIFI);

		return capabilities;
	}

	public ProxyInfo getDefaultProxy() { return null; }

	public LinkProperties getLinkProperties(Network network) { return null; }
}
