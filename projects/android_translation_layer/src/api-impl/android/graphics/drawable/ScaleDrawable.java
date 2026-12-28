package android.graphics.drawable;

import android.content.res.Resources;
import android.content.res.Resources.Theme;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.Gravity;
import com.android.internal.R;
import java.io.IOException;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

public class ScaleDrawable extends DrawableWrapper {

	private static final int MAX_LEVEL = 10000;

	private ScaleState state;

	public ScaleDrawable(Drawable drawable, int gravity, float scaleWidth, float scaleHeight) {
		this(new ScaleState(null, null), null);
		state.gravity = gravity;
		state.scale_width = scaleWidth;
		state.scale_height = scaleHeight;
		setDrawable(drawable);
	}

	ScaleDrawable() {
		this(new ScaleState(null, null), null);
	}

	private ScaleDrawable(ScaleState state, Resources res) {
		super(state, res);
		this.state = state;
		updateLevel();
	}

	@Override
	public void inflate(Resources r, XmlPullParser parser, AttributeSet attrs, Theme theme) throws XmlPullParserException, IOException {
		TypedArray a = obtainAttributes(r, theme, attrs, R.styleable.ScaleDrawable);
		state.scale_width = percentage(a, R.styleable.ScaleDrawable_scaleWidth);
		state.scale_height = percentage(a, R.styleable.ScaleDrawable_scaleHeight);
		state.gravity = a.getInt(R.styleable.ScaleDrawable_scaleGravity, state.gravity);
		state.intrinsic_minimum = a.getBoolean(R.styleable.ScaleDrawable_useIntrinsicSizeAsMinimum, false);
		state.initial_level = a.getInt(R.styleable.ScaleDrawable_level, 0);
		Drawable drawable = a.getDrawable(R.styleable.ScaleDrawable_drawable);
		a.recycle();
		if (drawable != null)
			setDrawable(drawable);
		inflateChildDrawable(r, parser, attrs, theme);
		updateLevel();
	}

	/** Either a fraction or, as older resources have it, the text "100%". */
	private static float percentage(TypedArray a, int attr) {
		TypedValue value = a.peekValue(attr);
		if (value == null)
			return -1;
		if (value.type == TypedValue.TYPE_FRACTION)
			return value.getFraction(1, 1);
		String text = a.getString(attr);
		return text != null && text.endsWith("%") ? Float.parseFloat(text.substring(0, text.length() - 1)) / 100 : -1;
	}

	private void updateLevel() {
		setLevel(state.initial_level);
	}

	@Override
	public void draw(Canvas canvas) {
		if (getDrawable() != null && getLevel() != 0)
			getDrawable().draw(canvas);
	}

	@Override
	protected boolean onLevelChange(int level) {
		super.onLevelChange(level);
		onBoundsChange(getBounds());
		invalidateSelf();
		return true;
	}

	@Override
	protected void onBoundsChange(Rect bounds) {
		Drawable drawable = getDrawable();
		if (drawable == null)
			return;
		int width = scale(bounds.width(), drawable.getIntrinsicWidth(), state.scale_width);
		int height = scale(bounds.height(), drawable.getIntrinsicHeight(), state.scale_height);
		if (width > 0 && height > 0) {
			Rect scaled = new Rect();
			Gravity.apply(state.gravity, width, height, bounds, scaled);
			drawable.setBounds(scaled);
		}
	}

	private int scale(int size, int intrinsic, float scale) {
		int minimum = state.intrinsic_minimum ? intrinsic : 0;
		return scale > 0 ? size - (int)((size - minimum) * (MAX_LEVEL - getLevel()) * scale / MAX_LEVEL) : size;
	}

	@Override
	DrawableWrapperState mutateConstantState() {
		state = new ScaleState(state, null);
		return state;
	}

	private static final class ScaleState extends DrawableWrapper.DrawableWrapperState {
		float scale_width = -1;
		float scale_height = -1;
		int gravity = Gravity.LEFT;
		boolean intrinsic_minimum = false;
		int initial_level = 0;

		ScaleState(ScaleState orig, Resources res) {
			super(orig, res);
			if (orig != null) {
				scale_width = orig.scale_width;
				scale_height = orig.scale_height;
				gravity = orig.gravity;
				intrinsic_minimum = orig.intrinsic_minimum;
				initial_level = orig.initial_level;
			}
		}

		@Override
		public Drawable newDrawable(Resources res) {
			return new ScaleDrawable(new ScaleState(this, res), res);
		}
	}
}
