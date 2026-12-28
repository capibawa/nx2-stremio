package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;

public abstract class DynamicDrawableSpan extends ReplacementSpan {
	public static final int ALIGN_BOTTOM = 0;
	public static final int ALIGN_BASELINE = 1;
	public static final int ALIGN_CENTER = 2;

	protected final int mVerticalAlignment;

	public DynamicDrawableSpan() {
		this(ALIGN_BOTTOM);
	}

	protected DynamicDrawableSpan(int verticalAlignment) {
		mVerticalAlignment = verticalAlignment;
	}

	public abstract Drawable getDrawable();

	public int getVerticalAlignment() {
		return mVerticalAlignment;
	}

	@Override
	public int getSize(Paint paint, CharSequence text, int start, int end, Paint.FontMetricsInt fm) {
		Rect bounds = getDrawable().getBounds();
		if (fm != null) {
			fm.ascent = fm.top = -bounds.bottom;
			fm.descent = fm.bottom = 0;
		}
		return bounds.right;
	}

	@Override
	public void draw(Canvas canvas, CharSequence text, int start, int end, float x, int top, int y, int bottom, Paint paint) {
		Drawable drawable = getDrawable();
		int drawable_top = bottom - drawable.getBounds().bottom;
		if (mVerticalAlignment == ALIGN_BASELINE)
			drawable_top -= bottom - y;
		else if (mVerticalAlignment == ALIGN_CENTER)
			drawable_top = top + (bottom - top) / 2 - drawable.getBounds().height() / 2;
		canvas.save();
		canvas.translate(x, drawable_top);
		drawable.draw(canvas);
		canvas.restore();
	}
}
