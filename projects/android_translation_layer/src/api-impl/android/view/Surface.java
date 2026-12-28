package android.view;

import android.graphics.SurfaceTexture;

public class Surface {
	public long widget;
	private SurfaceTexture texture;

	public Surface() {}

	/** What is drawn on it is not seen. */
	public Surface(SurfaceTexture surfaceTexture) {
		texture = surfaceTexture;
	}

	public boolean isValid() {
		return widget != 0 || texture != null;
	}

	public void release() {
		texture = null;
	}
}
