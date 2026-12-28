package android.renderscript;

import android.content.Context;

/** Not available. Whoever blurs pictures with it can do so without, and does when told by this exception. */
public class RenderScript {
	public static class RSMessageHandler implements Runnable {
		@Override
		public void run() {}
	}

	public static RenderScript create(Context context) {
		throw new RSRuntimeException("RenderScript is not available");
	}

	public static void releaseAllContexts() {}

	public void setMessageHandler(RSMessageHandler handler) {}
}
