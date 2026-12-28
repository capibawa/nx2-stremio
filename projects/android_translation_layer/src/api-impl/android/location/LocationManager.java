package android.location;

import java.util.Collections;
import java.util.List;

public class LocationManager {

	public Location getLastKnownLocation(String provider) {
		return null;
	}

	public List<String> getAllProviders() {
		return Collections.emptyList();
	}

	public List<String> getProviders(boolean enabledOnly) {
		return getAllProviders();
	}

	public boolean isProviderEnabled(String provider) {
		return false;
	}
}
