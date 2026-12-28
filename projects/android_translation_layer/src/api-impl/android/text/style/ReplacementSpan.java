package android.text.style;

import android.graphics.Canvas;
import android.graphics.Paint;

public abstract class ReplacementSpan extends MetricAffectingSpan {

	public abstract void draw(Canvas canvas, CharSequence text, int start, int end, float x, int top, int y, int bottom, Paint paint);

	public abstract int getSize(Paint paint, CharSequence text, int start, int end, Paint.FontMetricsInt fm);
}
