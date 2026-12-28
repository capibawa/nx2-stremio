package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.content.res.Resources.Theme;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.PorterDuff;
import android.graphics.Rect;
import android.util.AttributeSet;
import com.android.internal.R;
import java.io.IOException;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

/** Without the ripples, but with the light over what has the focus. */
public class RippleDrawable extends LayerDrawable {

	private Drawable light;

	public RippleDrawable(ColorStateList color, Drawable content, Drawable mask) {
		super(new Drawable[] {content, mask});
		if (mask != null)
			setId(getNumberOfLayers() - 1, R.id.mask);
		setColor(color);
	}

	RippleDrawable() {}

	private RippleDrawable(LayerState state, Resources res) {
		super(state, res);
	}

	@Override
	LayerState createConstantState(LayerState state, Resources res) {
		return new RippleState(state, this, res);
	}

	@Override
	public void inflate(Resources r, XmlPullParser parser, AttributeSet attrs, Theme theme) throws XmlPullParserException, IOException {
		TypedArray a = obtainAttributes(r, theme, attrs, R.styleable.RippleDrawable);
		ColorStateList color = a.getColorStateList(R.styleable.RippleDrawable_color);
		a.recycle();
		super.inflate(r, parser, attrs, theme);
		setColor(color);
	}

	public void setColor(ColorStateList color) {
		((RippleState)mLayerState).color = color;
		updateLight();
	}

	public void setRadius(int radius) {}

	public int getRadius() {
		return 0;
	}

	@Override
	public boolean isStateful() {
		return true;
	}

	@Override
	protected boolean onStateChange(int[] state) {
		boolean changed = super.onStateChange(state);
		boolean had_light = light != null;
		updateLight();
		return changed || had_light != (light != null);
	}

	private void updateLight() {
		light = null;
		boolean enabled = false;
		boolean focused = false;
		for (int state : getState()) {
			enabled |= state == R.attr.state_enabled;
			focused |= state == R.attr.state_focused;
		}
		ColorStateList color = ((RippleState)mLayerState).color;
		if (enabled && focused && color != null) {
			Drawable mask = findDrawableByLayerId(R.id.mask);
			if (mask == null && getNumberOfLayers() > 0)
				mask = getDrawable(0);
			ConstantState shape = mask != null ? mask.getConstantState() : null;
			if (shape != null) {
				/* Android's own strength: at most half, and six tenths of that */
				int argb = color.getColorForState(getState(), Color.BLACK);
				int alpha = (int)(Math.min(Color.alpha(argb), 128) * 0.6f);
				light = shape.newDrawable().mutate();
				light.setState(getState());
				light.setColorFilter(alpha << 24 | argb & 0xffffff, PorterDuff.Mode.SRC_IN);
				light.setBounds(mask.getBounds());
			}
		}
		invalidateSelf();
	}

	@Override
	protected void onBoundsChange(Rect bounds) {
		super.onBoundsChange(bounds);
		if (light != null)
			updateLight();
	}

	@Override
	public void draw(Canvas canvas) {
		final ChildDrawable[] array = mLayerState.mChildren;
		final int N = mLayerState.mNum;
		for (int i = 0; i < N; i++) {
			if (array[i].mId != R.id.mask)
				array[i].mDrawable.draw(canvas);
		}
		if (light != null)
			light.draw(canvas);
	}

	private static class RippleState extends LayerState {
		ColorStateList color;

		RippleState(LayerState orig, LayerDrawable owner, Resources res) {
			super(orig, owner, res);
			if (orig instanceof RippleState)
				color = ((RippleState)orig).color;
		}

		@Override
		public Drawable newDrawable() {
			return new RippleDrawable(this, null);
		}

		@Override
		public Drawable newDrawable(Resources res) {
			return new RippleDrawable(this, res);
		}
	}
}
