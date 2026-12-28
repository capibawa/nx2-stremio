package android.text.style;

import android.text.TextPaint;

public class UnderlineSpan extends CharacterStyle {
	@Override
	public void updateDrawState(TextPaint paint) {
		paint.setUnderlineText(true);
	}
}
