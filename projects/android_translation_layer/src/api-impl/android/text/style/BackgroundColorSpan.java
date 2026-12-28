package android.text.style;

import android.text.TextPaint;

public class BackgroundColorSpan extends CharacterStyle {
	private final int color;

	public BackgroundColorSpan(int color) {
		this.color = color;
	}

	@Override
	public void updateDrawState(TextPaint paint) {
		paint.bgColor = color;
	}

	public int getBackgroundColor() {
		return color;
	}
}
