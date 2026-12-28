package android.text.method;

import android.graphics.Rect;
import android.view.View;

/* lines aren't broken anyway where only one is asked for */
public class SingleLineTransformationMethod implements TransformationMethod {
	@Override
	public CharSequence getTransformation(CharSequence source, View view) {
		return source;
	}

	@Override
	public void onFocusChanged(View view, CharSequence sourceText, boolean focused, int direction, Rect previouslyFocusedRect) {}
}
