package android.graphics.drawable;

import android.content.res.Resources;
import android.content.res.Resources.Theme;
import android.content.res.TypedArray;
import android.graphics.Rect;
import android.util.AttributeSet;
import android.util.TypedValue;
import com.android.internal.R;
import java.io.IOException;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

public class InsetDrawable extends DrawableWrapper {

	private InsetState state;

	public InsetDrawable(Drawable drawable, int insetLeft, int insetTop, int insetRight, int insetBottom) {
		this(new InsetState(null, null), null);
		state.pixels = new int[] {insetLeft, insetTop, insetRight, insetBottom};
		setDrawable(drawable);
	}

	public InsetDrawable(Drawable drawable, int inset) {
		this(drawable, inset, inset, inset, inset);
	}

	InsetDrawable() {
		this(new InsetState(null, null), null);
	}

	private InsetDrawable(InsetState state, Resources res) {
		super(state, res);
		this.state = state;
	}

	@Override
	public void inflate(Resources r, XmlPullParser parser, AttributeSet attrs, Theme theme) throws XmlPullParserException, IOException {
		TypedArray a = obtainAttributes(r, theme, attrs, R.styleable.InsetDrawable);
		if (a.hasValue(R.styleable.InsetDrawable_inset)) {
			for (int side = 0; side < 4; side++)
				readInset(a, R.styleable.InsetDrawable_inset, side);
		}
		readInset(a, R.styleable.InsetDrawable_insetLeft, 0);
		readInset(a, R.styleable.InsetDrawable_insetTop, 1);
		readInset(a, R.styleable.InsetDrawable_insetRight, 2);
		readInset(a, R.styleable.InsetDrawable_insetBottom, 3);
		Drawable drawable = a.getDrawable(R.styleable.InsetDrawable_drawable);
		a.recycle();
		if (drawable != null)
			setDrawable(drawable);
		inflateChildDrawable(r, parser, attrs, theme);
	}

	private void readInset(TypedArray a, int attr, int side) {
		TypedValue value = a.peekValue(attr);
		if (value == null)
			return;
		if (value.type == TypedValue.TYPE_FRACTION)
			state.fractions[side] = value.getFraction(1, 1);
		else
			state.pixels[side] = a.getDimensionPixelOffset(attr, 0);
	}

	private int inset(int side, int size) {
		return state.pixels[side] + (int)(state.fractions[side] * size);
	}

	@Override
	public boolean getPadding(Rect padding) {
		boolean has_padding = super.getPadding(padding);
		Rect bounds = getBounds();
		int left = inset(0, bounds.width());
		int top = inset(1, bounds.height());
		int right = inset(2, bounds.width());
		int bottom = inset(3, bounds.height());
		padding.left += left;
		padding.top += top;
		padding.right += right;
		padding.bottom += bottom;
		return has_padding || (left | top | right | bottom) != 0;
	}

	@Override
	protected void onBoundsChange(Rect bounds) {
		super.onBoundsChange(new Rect(bounds.left + inset(0, bounds.width()), bounds.top + inset(1, bounds.height()),
		                              bounds.right - inset(2, bounds.width()), bounds.bottom - inset(3, bounds.height())));
	}

	private int intrinsic(int size, int start, int end) {
		float fraction = state.fractions[start] + state.fractions[end];
		if (size < 0 || fraction >= 1)
			return -1;
		return (int)(size / (1 - fraction)) + state.pixels[start] + state.pixels[end];
	}

	@Override
	public int getIntrinsicWidth() {
		return intrinsic(super.getIntrinsicWidth(), 0, 2);
	}

	@Override
	public int getIntrinsicHeight() {
		return intrinsic(super.getIntrinsicHeight(), 1, 3);
	}

	@Override
	DrawableWrapperState mutateConstantState() {
		state = new InsetState(state, null);
		return state;
	}

	private static final class InsetState extends DrawableWrapper.DrawableWrapperState {
		/* left, top, right, bottom */
		int[] pixels = new int[4];
		float[] fractions = new float[4];

		InsetState(InsetState orig, Resources res) {
			super(orig, res);
			if (orig != null) {
				pixels = orig.pixels.clone();
				fractions = orig.fractions.clone();
			}
		}

		@Override
		public Drawable newDrawable(Resources res) {
			return new InsetDrawable(new InsetState(this, res), res);
		}
	}
}
