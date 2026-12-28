package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.content.res.Resources.Theme;
import android.content.res.TypedArray;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.util.AttributeSet;

import com.android.internal.R;

import java.io.IOException;

import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

/** A picture that says which parts of it stretch, and how far content stays from its edges. */
public class NinePatchDrawable extends Drawable {
	private NinePatchState state;

	public NinePatchDrawable(Resources res, Bitmap bitmap, byte[] data, Rect padding, String name) {
		state = new NinePatchState();
		state.bitmap = bitmap;
		state.data = data;
		create();
	}

	/** scale: from the picture's pixels to the screen's */
	NinePatchDrawable(String path, float scale) {
		state = new NinePatchState();
		state.path = path;
		state.scale = scale;
		create();
	}

	NinePatchDrawable() {
		state = new NinePatchState();
	}

	private NinePatchDrawable(NinePatchState state) {
		this.state = state;
		create();
		updateTint();
	}

	private void create() {
		if (state.path != null)
			setPaintable(nativeCreate(state.path));
		else if (state.bitmap != null && state.data != null)
			setPaintable(nativeCreate(state.data, state.bitmap.getTexture()));
		if (paintable != 0)
			nativeGetSizes(paintable, state.scale, state.sizes);
	}

	@Override
	public void inflate(Resources r, XmlPullParser parser, AttributeSet attrs, Theme theme) throws XmlPullParserException, IOException {
		TypedArray a = theme != null ? theme.obtainStyledAttributes(attrs, R.styleable.NinePatchDrawable, 0, 0) : r.obtainAttributes(attrs, R.styleable.NinePatchDrawable);
		int src = a.getResourceId(R.styleable.NinePatchDrawable_src, 0);
		ColorStateList tint = a.getColorStateList(R.styleable.NinePatchDrawable_tint);
		a.recycle();
		Drawable picture = src != 0 ? r.getDrawable(src) : null;
		if (!(picture instanceof NinePatchDrawable))
			throw new XmlPullParserException(parser.getPositionDescription() + ": <nine-patch> requires a valid 9-patch source image");
		state = new NinePatchState(((NinePatchDrawable)picture).state);
		create();
		setTintList(tint);
	}

	@Override
	public void setTintList(ColorStateList tint) {
		mutate();
		state.tint = tint;
		updateTint();
		invalidateSelf();
	}

	private void updateTint() {
		if (paintable != 0)
			nativeSetTint(paintable, state.tint != null ? state.tint.getColorForState(getState(), state.tint.getDefaultColor()) : 0);
	}

	@Override
	public boolean isStateful() {
		return state.tint != null && state.tint.isStateful();
	}

	@Override
	protected boolean onStateChange(int[] stateSet) {
		if (!isStateful())
			return false;
		updateTint();
		return true;
	}

	@Override
	public boolean getPadding(Rect padding) {
		padding.set(state.sizes[0], state.sizes[1], state.sizes[2], state.sizes[3]);
		return (padding.left | padding.top | padding.right | padding.bottom) != 0;
	}

	@Override
	public int getIntrinsicWidth() {
		return paintable != 0 ? state.sizes[4] : -1;
	}

	@Override
	public int getIntrinsicHeight() {
		return paintable != 0 ? state.sizes[5] : -1;
	}

	@Override
	public Drawable mutate() {
		if (state.shared)
			state = new NinePatchState(state);
		return this;
	}

	@Override
	public ConstantState getConstantState() {
		state.shared = true;
		return state;
	}

	private static class NinePatchState extends ConstantState {
		String path;
		Bitmap bitmap;
		byte[] data;
		float scale = 1;
		ColorStateList tint;
		boolean shared;
		/** padding left, top, right, bottom, width, height */
		int[] sizes = new int[6];

		NinePatchState() {}

		NinePatchState(NinePatchState other) {
			path = other.path;
			bitmap = other.bitmap;
			data = other.data;
			scale = other.scale;
			tint = other.tint;
			sizes = other.sizes;
		}

		@Override
		public int getChangingConfigurations() {
			return 0;
		}

		@Override
		public Drawable newDrawable() {
			return new NinePatchDrawable(this);
		}

		@Override
		public Drawable newDrawable(Resources res) {
			return new NinePatchDrawable(this);
		}
	}

	private native long nativeCreate(byte[] data, long texture);
	private native long nativeCreate(String path);
	private native void nativeGetSizes(long paintable, float scale, int[] sizes);
	private native void nativeSetTint(long paintable, int tint);
}
