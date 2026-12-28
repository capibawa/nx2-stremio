package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.content.res.Resources.Theme;
import android.content.res.TypedArray;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.Rect;
import android.graphics.Shader;
import android.util.AttributeSet;
import android.view.Gravity;
import com.android.internal.R;
import java.io.IOException;
import java.io.InputStream;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

public class BitmapDrawable extends Drawable {

	private Bitmap bitmap;
	private int gravity = Gravity.FILL;
	private ColorFilter colorFilter;
	private ColorStateList tint;
	private PorterDuff.Mode tintMode = DEFAULT_TINT_MODE;
	private PorterDuffColorFilter tintFilter;
	private final Paint paint = new Paint();
	private final Rect destination = new Rect();

	public BitmapDrawable() {
	}

	public BitmapDrawable(Resources res, Bitmap bitmap) {
		this.bitmap = bitmap;
	}

	public BitmapDrawable(Bitmap bitmap) {
		this.bitmap = bitmap;
	}

	public BitmapDrawable(Resources res, InputStream inputStream) {
		this(res, BitmapFactory.decodeStream(inputStream));
	}

	private BitmapDrawable(BitmapDrawable other) {
		bitmap = other.bitmap;
		gravity = other.gravity;
		tint = other.tint;
		tintMode = other.tintMode;
		updateTint();
	}

	public Bitmap getBitmap() {
		return bitmap;
	}

	@Override
	public void inflate(Resources r, XmlPullParser parser, AttributeSet attrs, Theme theme)
	    throws XmlPullParserException, IOException {
		final TypedArray a = obtainAttributes(r, theme, attrs, R.styleable.BitmapDrawable);
		Drawable source = a.getDrawable(R.styleable.BitmapDrawable_src);
		if (source instanceof BitmapDrawable)
			bitmap = ((BitmapDrawable)source).bitmap;
		gravity = a.getInt(R.styleable.BitmapDrawable_gravity, gravity);
		if (a.hasValue(R.styleable.BitmapDrawable_tint))
			setTintList(a.getColorStateList(R.styleable.BitmapDrawable_tint));
		setAlpha((int)(a.getFloat(R.styleable.BitmapDrawable_alpha, 1) * 255 + .5f));
		a.recycle();
		if (bitmap == null)
			throw new XmlPullParserException("<bitmap> needs a valid `src' attribute");
	}

	@Override
	public void draw(Canvas canvas) {
		if (bitmap == null)
			return;
		Rect bounds = getBounds();
		if (gravity == Gravity.FILL)
			destination.set(bounds);
		else
			Gravity.apply(gravity, bitmap.getWidth(), bitmap.getHeight(), bounds, destination);
		paint.setColorFilter(colorFilter != null ? colorFilter : tintFilter);
		canvas.drawBitmap(bitmap, null, destination, paint);
	}

	@Override
	public int getIntrinsicWidth() {
		return bitmap != null ? bitmap.getWidth() : -1;
	}

	@Override
	public int getIntrinsicHeight() {
		return bitmap != null ? bitmap.getHeight() : -1;
	}

	@Override
	public void setAlpha(int alpha) {
		if (alpha != paint.getAlpha()) {
			paint.setAlpha(alpha);
			invalidateSelf();
		}
	}

	@Override
	public int getAlpha() {
		return paint.getAlpha();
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

	public void setTileModeX(Shader.TileMode mode) {}

	public Paint getPaint() {
		return paint;
	}

	public void setGravity(int gravity) {
		this.gravity = gravity;
		invalidateSelf();
	}

	@Override
	public ConstantState getConstantState() {
		return new ConstantState() {
			@Override
			public Drawable newDrawable() {
				return new BitmapDrawable(BitmapDrawable.this);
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
