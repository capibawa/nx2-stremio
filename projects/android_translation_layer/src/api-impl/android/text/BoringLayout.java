package android.text;

public class BoringLayout extends Layout {

	public BoringLayout(CharSequence source, TextPaint paint, int outerwidth, Layout.Alignment align, float spacingMult, float spacingAdd, BoringLayout.Metrics metrics, boolean includePad) {
		super(source, paint, outerwidth, align, null, spacingMult, spacingAdd, includePad, null, 0, Integer.MAX_VALUE);
	}

	public static class Metrics extends android.graphics.Paint.FontMetricsInt {
		public int width;
	};

	public static Metrics isBoring(CharSequence source, TextPaint paint, Metrics metrics) {
		return metrics;
	}

	public static Metrics isBoring(CharSequence source, TextPaint paint) {
		return null;
	}
}
