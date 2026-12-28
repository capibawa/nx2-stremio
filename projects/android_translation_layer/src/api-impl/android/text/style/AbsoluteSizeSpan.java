package android.text.style;

import android.text.TextPaint;

public class AbsoluteSizeSpan extends MetricAffectingSpan {
	private final int size;
	private final boolean dip;

	public AbsoluteSizeSpan(int size) {
		this(size, false);
	}

	public AbsoluteSizeSpan(int size, boolean dip) {
		this.size = size;
		this.dip = dip;
	}

	@Override
	public void updateDrawState(TextPaint paint) {
		paint.setTextSize(dip ? size * paint.density : size);
	}

	@Override
	public void updateMeasureState(TextPaint paint) {
		updateDrawState(paint);
	}

	public int getSize() {
		return size;
	}

	public boolean getDip() {
		return dip;
	}
}
