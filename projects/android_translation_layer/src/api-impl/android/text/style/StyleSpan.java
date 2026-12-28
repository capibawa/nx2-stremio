package android.text.style;

import android.graphics.Typeface;
import android.text.TextPaint;
import android.text.ParcelableSpan;

public class StyleSpan extends MetricAffectingSpan implements ParcelableSpan {

	private int style;

	public StyleSpan(int style) {
		this.style = style;
	}

	@Override
	public void updateDrawState(TextPaint paint) {
		Typeface old = paint.getTypeface();
		paint.setTypeface(Typeface.create(old, (old != null ? old.getStyle() : 0) | style));
	}

	@Override
	public void updateMeasureState(TextPaint paint) {
		updateDrawState(paint);
	}

	public int getStyle() {
		return style;
	}
}
