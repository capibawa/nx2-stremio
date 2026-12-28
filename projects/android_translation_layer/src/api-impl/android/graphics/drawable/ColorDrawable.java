package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.content.res.Resources.Theme;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.util.AttributeSet;
import com.android.internal.R;
import java.io.IOException;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

public class ColorDrawable extends Drawable {

	private int base_color;
	private int alpha = 255;
	private ColorFilter colorFilter;
	private ColorStateList tint;
	private PorterDuff.Mode tintMode = DEFAULT_TINT_MODE;
	private PorterDuffColorFilter tintFilter;
	private final Paint paint = new Paint();

	public ColorDrawable() {
		setColor(Color.TRANSPARENT);
	}

	public ColorDrawable(int color) {
		setColor(color);
	}

	@Override
	public void inflate(Resources r, XmlPullParser parser, AttributeSet attrs, Theme theme) throws XmlPullParserException, IOException {
		TypedArray a = obtainAttributes(r, theme, attrs, R.styleable.ColorDrawable);
		setColor(a.getColor(R.styleable.ColorDrawable_color, base_color));
		a.recycle();
	}

	public int getColor() {
		return paint.getColor();
	}

	public void setColor(int color) {
		base_color = color;
		updateColor();
	}

	private void updateColor() {
		int color = (Color.alpha(base_color) * (alpha + (alpha >> 7)) >> 8) << 24 | base_color & 0xffffff;
		if (color != paint.getColor()) {
			paint.setColor(color);
			invalidateSelf();
		}
	}

	@Override
	public void draw(Canvas canvas) {
		paint.setColorFilter(colorFilter != null ? colorFilter : tintFilter);
		if (Color.alpha(paint.getColor()) != 0 || paint.getColorFilter() != null)
			canvas.drawRect(getBounds(), paint);
	}

	@Override
	public void setAlpha(int alpha) {
		this.alpha = alpha;
		updateColor();
	}

	@Override
	public int getAlpha() {
		return Color.alpha(paint.getColor());
	}

	@Override
	public void setColorFilter(ColorFilter filter) {
		colorFilter = filter;
		invalidateSelf();
	}

	@Override
	public ColorFilter getColorFilter() {
		return colorFilter;
	}

	@Override
	public void setTintList(ColorStateList tint) {
		this.tint = tint;
		updateTint();
	}

	@Override
	public void setTintMode(PorterDuff.Mode tintMode) {
		this.tintMode = tintMode;
		updateTint();
	}

	private void updateTint() {
		tintFilter = updateTintFilter(tintFilter, tint, tintMode);
		invalidateSelf();
	}

	@Override
	public boolean isStateful() {
		return tint != null && tint.isStateful();
	}

	@Override
	protected boolean onStateChange(int[] stateSet) {
		if (!isStateful())
			return false;
		updateTint();
		return true;
	}

	@Override
	public void getOutline(Outline outline) {
		outline.setRect(getBounds());
		outline.setAlpha(getAlpha() / 255f);
	}

	@Override
	public ConstantState getConstantState() {
		return new ConstantState() {
			private final int color = base_color;

			@Override
			public Drawable newDrawable() {
				return new ColorDrawable(color);
			}

			@Override
			public Drawable newDrawable(Resources res) {
				return newDrawable();
			}

			@Override
			public int getChangingConfigurations() {
				return 0;
			}
		};
	}
}
