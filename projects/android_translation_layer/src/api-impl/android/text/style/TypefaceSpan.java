package android.text.style;

import android.graphics.Typeface;
import android.text.TextPaint;

public class TypefaceSpan extends MetricAffectingSpan {
	private final String family;
	private final Typeface typeface;

	public TypefaceSpan(String family) {
		this.family = family;
		typeface = null;
	}

	public TypefaceSpan(Typeface typeface) {
		this.typeface = typeface;
		family = null;
	}

	@Override
	public void updateDrawState(TextPaint paint) {
		Typeface old = paint.getTypeface();
		paint.setTypeface(typeface != null ? typeface : Typeface.create(family, old != null ? old.getStyle() : 0));
	}

	@Override
	public void updateMeasureState(TextPaint paint) {
		updateDrawState(paint);
	}

	public String getFamily() {
		return family;
	}

	public Typeface getTypeface() {
		return typeface;
	}
}
