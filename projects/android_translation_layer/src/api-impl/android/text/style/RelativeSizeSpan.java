package android.text.style;

import android.text.TextPaint;

public class RelativeSizeSpan extends MetricAffectingSpan {
	private final float proportion;

	public RelativeSizeSpan(float proportion) {
		this.proportion = proportion;
	}

	@Override
	public void updateDrawState(TextPaint paint) {
		paint.setTextSize(paint.getTextSize() * proportion);
	}

	@Override
	public void updateMeasureState(TextPaint paint) {
		updateDrawState(paint);
	}

	public float getSizeChange() {
		return proportion;
	}
}
