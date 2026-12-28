package android.util;

import java.util.HashSet;

/** Tells once of each framework method the app called that has only a stand-in here. */
public final class MissingApi {
	private static final HashSet<String> told = new HashSet<>();

	public static synchronized void called(String method) {
		if (told.add(method)) {
			StackTraceElement[] trace = new Throwable().getStackTrace();
			Log.w("MissingApi", method + " is not implemented; called from " + (trace.length > 2 ? trace[2] : "native code"));
		}
	}
}
