package android.location;

import android.atl.annotation.Export;
import android.os.Bundle;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public class LocationManager {

	static Set<LocationListener> listeners = new HashSet<>();

	public Location getLastKnownLocation(String provider) {
		return null;
	}

	public void requestLocationUpdates(String provider, long minTimeMs, float minDistanceM, LocationListener listener) {
		listeners.add(listener);
		nativeGetLocation();
	}

	private native void nativeGetLocation();

	@Export
	private static void locationUpdated(double latitude,
	                                    double longitude,
	                                    double altitude,
	                                    double accuracy,
	                                    double speed,
	                                    double bearing,
	                                    long timestamp) {
		for (LocationListener locationListener : listeners) {
			locationListener.onLocationChanged(new Location(latitude, longitude, altitude, accuracy, speed, bearing, timestamp));
		}
	}

	public boolean sendExtraCommand(String provider, String command, Bundle extras) {
		return true;
	}

	public void removeUpdates(LocationListener listener) {
	}

	public List<String> getAllProviders() {
		if (System.getenv("ATL_UGLY_ENABLE_LOCATION") != null)
			return Arrays.asList("xdgportal");
		else
			return Collections.emptyList();
	}

	public List<String> getProviders(boolean enabledOnly) {
		return getAllProviders();
	}

	public boolean isProviderEnabled(String provider) {
		return System.getenv("ATL_UGLY_ENABLE_LOCATION") != null;
	}
}
