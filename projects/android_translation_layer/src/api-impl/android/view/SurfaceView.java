package android.view;

import android.atl.GskCanvas;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.util.AttributeSet;
import java.util.ArrayList;

public class SurfaceView extends View {

	private final ArrayList<SurfaceHolder.Callback> mCallbacks = new ArrayList<SurfaceHolder.Callback>();
	/* Where the surface is on the screen; empty while there is none. */
	private final Rect mFrame = new Rect();
	private final int[] mLocation = new int[2];
	private boolean mCreating;

	private final ViewTreeObserver.OnPreDrawListener mPreDrawListener = new ViewTreeObserver.OnPreDrawListener() {
		@Override
		public boolean onPreDraw() {
			updateSurface(true);
			return true;
		}
	};

	public SurfaceView(Context context) {
		super(context);
	}

	public SurfaceView(Context context, AttributeSet attrs) {
		super(context, attrs);
	}

	public SurfaceView(Context context, AttributeSet attrs, int defStyleAttr) {
		super(context, attrs, defStyleAttr);
	}

	public SurfaceView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
		super(context, attrs, defStyleAttr, defStyleRes);
	}

	@Override
	protected void onAttachedToWindow() {
		super.onAttachedToWindow();
		getViewTreeObserver().addOnPreDrawListener(mPreDrawListener);
	}

	@Override
	protected void onDetachedFromWindow() {
		getViewTreeObserver().removeOnPreDrawListener(mPreDrawListener);
		updateSurface(false);
		super.onDetachedFromWindow();
	}

	@Override
	public void setVisibility(int visibility) {
		super.setVisibility(visibility);
		if (visibility != VISIBLE)
			updateSurface(false);
	}

	/* As on Android, the surface exists while the view is attached, visible
	 * and has a size, and its holders are told when it comes and goes. */
	private void updateSurface(boolean attached) {
		boolean had = !mFrame.isEmpty();
		int width = mFrame.width();
		int height = mFrame.height();

		if (attached && getVisibility() == VISIBLE && getWidth() > 0 && getHeight() > 0) {
			getLocationInWindow(mLocation);
			if (had && mFrame.left == mLocation[0] && mFrame.top == mLocation[1] && width == getWidth() && height == getHeight())
				return;
			mFrame.set(mLocation[0], mLocation[1], mLocation[0] + getWidth(), mLocation[1] + getHeight());
		} else if (had) {
			for (SurfaceHolder.Callback c : callbacks())
				c.surfaceDestroyed(mSurfaceHolder);
			mSurface.widget = 0;
			mFrame.setEmpty();
		} else {
			return;
		}
		native_setPlace(widget, mFrame.left, mFrame.top, mFrame.right, mFrame.bottom);
		if (mFrame.isEmpty())
			return;
		mSurface.widget = widget;
		mCreating = !had;
		if (!had) {
			for (SurfaceHolder.Callback c : callbacks())
				c.surfaceCreated(mSurfaceHolder);
		}
		if (!had || width != mFrame.width() || height != mFrame.height()) {
			for (SurfaceHolder.Callback c : callbacks())
				c.surfaceChanged(mSurfaceHolder, PixelFormat.RGBA_8888, mFrame.width(), mFrame.height());
		}
		mCreating = false;
	}

	/* A copy: a callback may add or remove others. */
	private SurfaceHolder.Callback[] callbacks() {
		synchronized (mCallbacks) {
			return mCallbacks.toArray(new SurfaceHolder.Callback[0]);
		}
	}

	@Override
	protected native long native_constructor(Context context, AttributeSet attrs);

	private static native void native_setPlace(long widget, int left, int top, int right, int bottom);
	private static native void native_setOver(long widget, boolean over);
	protected native long native_createSnapshot();
	protected native void native_postSnapshot(long surfaceView, long snapshot);

	public SurfaceHolder getHolder() {
		return mSurfaceHolder;
	}

	final Surface mSurface = new Surface();

	private final SurfaceHolder mSurfaceHolder = new SurfaceHolder() {
		private static final String LOG_TAG = "SurfaceHolder";

		@Override
		public boolean isCreating() {
			return mCreating;
		}

		@Override
		public void addCallback(Callback callback) {
			synchronized (mCallbacks) {
				if (mCallbacks.contains(callback) == false) {
					mCallbacks.add(callback);
				}
			}
		}

		@Override
		public void removeCallback(Callback callback) {
			synchronized (mCallbacks) {
				mCallbacks.remove(callback);
			}
		}

		@Override
		public void setFixedSize(int width, int height) {
			/*		if (mRequestedWidth != width || mRequestedHeight != height) {
					mRequestedWidth = width;
					mRequestedHeight = height;
					requestLayout();
					}*/
		}

		@Override
		public void setSizeFromLayout() {
			/*		if (mRequestedWidth != -1 || mRequestedHeight != -1) {
					mRequestedWidth = mRequestedHeight = -1;
					requestLayout();
					}*/
		}

		@Override
		public void setFormat(int format) {
			/*
					// for backward compatibility reason, OPAQUE always
					// means 565 for SurfaceView
					if (format == PixelFormat.OPAQUE)
					format = PixelFormat.RGB_565;

					mRequestedFormat = format;
					if (mWindow != null) {
					updateWindow(false, false);
					}*/
		}

		/**
		 * @deprecated setType is now ignored.
		 */
		@Override
		@Deprecated
		public void setType(int type) {}

		@Override
		public void setKeepScreenOn(boolean screenOn) {
			SurfaceView.this.setKeepScreenOn(screenOn);
		}

		/**
		 * Gets a {@link Canvas} for drawing into the SurfaceView's Surface
		 *
		 * After drawing into the provided {@link Canvas}, the caller must
		 * invoke {@link #unlockCanvasAndPost} to post the new contents to the surface.
		 *
		 * The caller must redraw the entire surface.
		 * @return A canvas for drawing into the surface.
		 */
		@Override
		public Canvas lockCanvas() {
			return internalLockCanvas(null);
		}

		/**
		 * Gets a {@link Canvas} for drawing into the SurfaceView's Surface
		 *
		 * After drawing into the provided {@link Canvas}, the caller must
		 * invoke {@link #unlockCanvasAndPost} to post the new contents to the surface.
		 *
		 * @param inOutDirty A rectangle that represents the dirty region that the caller wants
		 * to redraw.  This function may choose to expand the dirty rectangle if for example
		 * the surface has been resized or if the previous contents of the surface were
		 * not available.  The caller must redraw the entire dirty region as represented
		 * by the contents of the inOutDirty rectangle upon return from this function.
		 * The caller may also pass <code>null</code> instead, in the case where the
		 * entire surface should be redrawn.
		 * @return A canvas for drawing into the surface.
		 */
		@Override
		public Canvas lockCanvas(Rect inOutDirty) {
			return internalLockCanvas(inOutDirty);
		}

		private final Canvas internalLockCanvas(Rect dirty) {
			/*		mSurfaceLock.lock();

					if (DEBUG) Log.i(TAG, "Locking canvas... stopped="
						+ mDrawingStopped + ", win=" + mWindow);

					Canvas c = null;
					if (!mDrawingStopped && mWindow != null) {
					try {
						c = mSurface.lockCanvas(dirty);
					} catch (Exception e) {
						Log.e(LOG_TAG, "Exception locking surface", e);
					}
					}

					if (DEBUG) Log.i(TAG, "Returned canvas: " + c);
					if (c != null) {
					mLastLockTime = SystemClock.uptimeMillis();
					return c;
					}

					// If the Surface is not ready to be drawn, then return null,
					// but throttle calls to this function so it isn't called more
					// than every 100ms.
					long now = SystemClock.uptimeMillis();
					long nextTime = mLastLockTime + 100;
					if (nextTime > now) {
					try {
						Thread.sleep(nextTime-now);
					} catch (InterruptedException e) {
					}
					now = SystemClock.uptimeMillis();
					}
					mLastLockTime = now;
					mSurfaceLock.unlock();
			*/
			if (getWidth() == 0 || getHeight() == 0)
				return null;

			return new GskCanvas(native_createSnapshot());
		}

		/**
		 * Posts the new contents of the {@link Canvas} to the surface and
		 * releases the {@link Canvas}.
		 *
		 * @param canvas The canvas previously obtained from {@link #lockCanvas}.
		 */
		@Override
		public void unlockCanvasAndPost(Canvas canvas) {
			native_postSnapshot(widget, ((GskCanvas)canvas).snapshot);
			//		mSurface.unlockCanvasAndPost(canvas);
			//		mSurfaceLock.unlock();
		}

		@Override
		public Surface getSurface() {
			return mSurface;
		}

		@Override
		public Rect getSurfaceFrame() {
			return new Rect(0, 0, mFrame.width(), mFrame.height());
		}
	};

	public void setZOrderOnTop(boolean onTop) {
		/* TODO */
	}

	public void setZOrderMediaOverlay(boolean mediaOverlay) {
		native_setOver(widget, mediaOverlay);
	}
}
