package android.text;

import android.atl.GskCanvas;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.text.style.CharacterStyle;
import android.text.style.LineHeightSpan;
import android.text.style.MetricAffectingSpan;
import android.text.style.ReplacementSpan;

public class Layout {

	public enum Alignment {
		ALIGN_NORMAL,
		ALIGN_OPPOSITE,
		ALIGN_CENTER,
		ALIGN_LEFT,
		ALIGN_RIGHT,
	}

	public static final int DIR_LEFT_TO_RIGHT = 1;
	public static final int DIR_RIGHT_TO_LEFT = -1;

	public class Directions {}

	private long layout; // native PangoLayout
	private final CharSequence text;
	private final TextPaint paint;
	private final float spacing_mult;
	private final float spacing_add;
	private final Alignment align;
	private boolean ellipsized;

	/** What Android computes for each line, as distances from the top of the layout; one more for the end. */
	private int[] tops;
	private int[] baselines;
	private int top_padding;
	private int bottom_padding;

	protected Layout(CharSequence text, TextPaint paint, int width, Layout.Alignment align, float spacingMult, float spacingAdd) {
		this(text, paint, width, align, null, spacingMult, spacingAdd, false, null, 0, Integer.MAX_VALUE);
	}

	/** Without ellipsize, max_lines cuts nothing: Android leaves that to who draws. */
	Layout(CharSequence text, TextPaint paint, int width, Alignment align, TextDirectionHeuristic textDir, float spacingMult, float spacingAdd,
	       boolean includePad, TextUtils.TruncateAt ellipsize, int ellipsizedWidth, int maxLines) {
		this.text = text != null ? text : "";
		this.paint = paint;
		this.spacing_mult = spacingMult;
		this.spacing_add = spacingAdd;
		this.align = align != null ? align : Alignment.ALIGN_NORMAL;
		boolean cut = ellipsize != null && ellipsize != TextUtils.TruncateAt.MARQUEE;
		if (cut && ellipsizedWidth > 0 && ellipsizedWidth < width)
			width = ellipsizedWidth;
		if (textDir == null)
			textDir = TextDirectionHeuristics.FIRSTSTRONG_LTR;
		boolean rtl = textDir.isRtl(this.text, 0, this.text.length());
		// Pango finds the direction of each paragraph as these two do
		boolean by_paragraph = textDir == TextDirectionHeuristics.FIRSTSTRONG_LTR || textDir == TextDirectionHeuristics.FIRSTSTRONG_RTL;
		layout = createNative(this.text, paint, width, rtl, by_paragraph);
		// Pango swaps the sides for a paragraph of the other direction
		boolean right = this.align == Alignment.ALIGN_RIGHT || this.align == (rtl ? Alignment.ALIGN_NORMAL : Alignment.ALIGN_OPPOSITE);
		native_set_alignment(layout, this.align == Alignment.ALIGN_CENTER ? 1 : right ? 2 : 0);
		Paint.FontMetricsInt metrics = paint.getFontMetricsInt();
		if (!(this.text instanceof Spanned)) // before Pango is asked for the lines, else it makes them again
			native_set_line_height(layout, metrics.descent - metrics.ascent + extraBelow(metrics));
		if (cut)
			ellipsized = native_set_ellipsize(layout, ellipsize.ordinal() + 1, maxLines);
		computeLines(includePad, metrics);
	}

	/** Spans change the font, color or lines of a part of the text, or leave a gap for something else. */
	private static long createNative(CharSequence text, TextPaint paint, int width, boolean rtl, boolean byParagraph) {
		long layout = native_constructor(text.toString(), paint.paint, width, rtl, byParagraph);
		if (!(text instanceof Spanned))
			return layout;
		Spanned spanned = (Spanned)text;
		int next;
		for (int start = 0; start < spanned.length(); start = next) {
			next = spanned.nextSpanTransition(start, spanned.length(), CharacterStyle.class);
			TextPaint span_paint = paintAt(spanned, start, next, paint);
			if (span_paint == null)
				continue;
			native_set_span(layout, start, next, span_paint.paint, span_paint.bgColor);
			for (ReplacementSpan span : spanned.getSpans(start, next, ReplacementSpan.class)) {
				if (spanned.getSpanStart(span) == start) {
					Paint.FontMetricsInt metrics = span_paint.getFontMetricsInt();
					int size = span.getSize(span_paint, text, start, spanned.getSpanEnd(span), metrics);
					native_set_gap(layout, start, spanned.getSpanEnd(span), size, metrics.ascent, metrics.descent);
				}
			}
		}
		return layout;
	}

	/** The paint for a part of the text in which no span starts or ends; null if it has none. */
	private static TextPaint paintAt(Spanned text, int start, int end, TextPaint paint) {
		CharacterStyle[] spans = text.getSpans(start, end, CharacterStyle.class);
		TextPaint result = null;
		for (CharacterStyle span : spans) {
			// getSpans also gives those that only touch the part
			if (text.getSpanStart(span) >= end || text.getSpanEnd(span) <= start)
				continue;
			if (result == null) {
				result = new TextPaint(paint);
				result.set(paint);
				result.bgColor = 0;
			}
			span.updateDrawState(result);
		}
		return result;
	}

	/** The height of a line comes from the metrics of its fonts, as Android rounds them, and from the spans about it. */
	private Paint.FontMetricsInt metricsOfLine(Spanned spanned, int line, int top) {
		Paint.FontMetricsInt metrics = paint.getFontMetricsInt();
		int start = native_get_line_start(layout, line);
		// as on Android, a cut line is the rest of its paragraph
		int end = isEllipsized(line) ? TextUtils.indexOf(text, '\n', start) : native_get_line_end(layout, line);
		if (end < 0)
			end = text.length();
		int next;
		boolean first = true;
		for (int i = start; i < end; i = next) {
			next = spanned.nextSpanTransition(i, end, MetricAffectingSpan.class);
			TextPaint span_paint = paintAt(spanned, i, next, paint);
			Paint.FontMetricsInt part = (span_paint != null ? span_paint : paint).getFontMetricsInt();
			for (ReplacementSpan span : spanned.getSpans(i, next, ReplacementSpan.class))
				span.getSize(span_paint, text, spanned.getSpanStart(span), spanned.getSpanEnd(span), part);
			if (first) {
				metrics = part;
				first = false;
			} else {
				metrics.top = Math.min(metrics.top, part.top);
				metrics.ascent = Math.min(metrics.ascent, part.ascent);
				metrics.descent = Math.max(metrics.descent, part.descent);
				metrics.bottom = Math.max(metrics.bottom, part.bottom);
			}
		}
		for (LineHeightSpan span : spanned.getSpans(start, end, LineHeightSpan.class))
			span.chooseHeight(text, start, end, top, top, metrics);
		return metrics;
	}

	private int extraBelow(Paint.FontMetricsInt metrics) {
		return Math.round((metrics.descent - metrics.ascent) * (spacing_mult - 1) + spacing_add);
	}

	private void computeLines(boolean includePad, Paint.FontMetricsInt metrics) {
		int count = native_get_line_count(layout);
		tops = new int[count + 1];
		baselines = new int[count];
		for (int i = 0; i < count; i++) {
			if (text instanceof Spanned)
				metrics = metricsOfLine((Spanned)text, i, tops[i]);
			int above = metrics.ascent;
			int below = metrics.descent;
			if (i == 0 && includePad) {
				top_padding = metrics.top - above;
				above = metrics.top;
			}
			if (i == count - 1 && includePad) {
				bottom_padding = metrics.bottom - below;
				below = metrics.bottom;
			}
			int extra = i < count - 1 ? extraBelow(metrics) : 0;
			baselines[i] = tops[i] - above;
			tops[i + 1] = baselines[i] + below + extra;
		}
		if (count > 1) {
			if (text instanceof Spanned)
				native_set_line_height(layout, baselines[1] - baselines[0]);
			native_level_lines(layout);
		}
	}

	@Override
	protected void finalize() throws Throwable {
		try {
			native_free(layout);
		} finally {
			super.finalize();
		}
	}

	private void checkLine(int line) {
		if (line < 0 || line >= getLineCount())
			throw new ArrayIndexOutOfBoundsException(line);
	}

	public int getLineCount() {
		return baselines.length;
	}

	public float getLineWidth(int line) {
		checkLine(line);
		return native_get_line_width(layout, line);
	}

	public float getLineMax(int line) {
		return getLineWidth(line);
	}

	public final TextPaint getPaint() {
		return paint;
	}

	/** How many characters it is isn't known, only that some are left out. */
	public int getEllipsisCount(int line) {
		checkLine(line);
		return isEllipsized(line) ? 1 : 0;
	}

	public int getEllipsisStart(int line) {
		checkLine(line);
		return isEllipsized(line) ? Math.max(getLineEnd(line) - getLineStart(line) - 1, 0) : 0;
	}

	private boolean isEllipsized(int line) {
		return ellipsized && line == getLineCount() - 1;
	}

	public final CharSequence getText() { return text; }

	public final int getWidth() {
		return native_get_width(layout);
	}

	public int getHeight() {
		return tops[tops.length - 1];
	}

	/**
	 * A layout on its way through Canvas.drawText(). Compose draws on a canvas of its own, which only passes calls on:
	 * drawn line by line as plain text, its layouts had no ellipsis and no spans.
	 */
	public static final class Lines implements CharSequence {
		private final Layout layout;

		private Lines(Layout layout) {
			this.layout = layout;
		}

		public void draw(GskCanvas canvas) {
			native_draw(layout.layout, canvas.snapshot, layout.paint.paint, layout.baselines[0]);
		}

		@Override
		public int length() { return layout.text.length(); }

		@Override
		public char charAt(int index) { return layout.text.charAt(index); }

		@Override
		public CharSequence subSequence(int start, int end) { return layout.text.subSequence(start, end); }

		@Override
		public String toString() { return layout.text.toString(); }
	}

	public void draw(Canvas canvas) {
		canvas.drawText(new Lines(this), 0, text.length(), 0, 0, paint);
		if (!(text instanceof Spanned))
			return;
		Spanned spanned = (Spanned)text;
		for (ReplacementSpan span : spanned.getSpans(0, text.length(), ReplacementSpan.class)) {
			int start = spanned.getSpanStart(span);
			int line = getLineForOffset(start);
			float x = getPrimaryHorizontal(start); // the right edge of what is read from there
			if (isRtlCharAt(start))
				x -= span.getSize(paint, text, start, spanned.getSpanEnd(span), null);
			span.draw(canvas, text, start, spanned.getSpanEnd(span), x, getLineTop(line), getLineBaseline(line), getLineBottom(line), paint);
		}
	}

	public void draw(Canvas canvas, Path selectionHighlight, Paint paint, int selectionOffset) {
		draw(canvas);
	}

	public int getParagraphDirection(int line) {
		checkLine(line);
		return native_is_line_rtl(layout, line) ? DIR_RIGHT_TO_LEFT : DIR_LEFT_TO_RIGHT;
	}

	public static float getDesiredWidth(CharSequence source, int start, int end, TextPaint paint) {
		return getDesiredWidth(start == 0 && end == source.length() ? source : source.subSequence(start, end), paint);
	}

	public static float getDesiredWidth(CharSequence source, TextPaint paint) {
		long layout = createNative(source != null ? source : "", paint, -1, false, true);
		// Pango leaves out the space after the last letter, but wants room for it when it breaks lines
		float width = native_get_desired_width(layout) + paint.getLetterSpacing() * paint.getTextSize();
		native_free(layout);
		return width;
	}

	public int getLineBaseline(int line) {
		checkLine(line);
		return baselines[line];
	}

	public final int getLineAscent(int line) {
		checkLine(line);
		return tops[line] - baselines[line];
	}

	public int getLineDescent(int line) {
		checkLine(line);
		return tops[line + 1] - baselines[line];
	}

	public int getTopPadding() { return top_padding; }

	public int getBottomPadding() { return bottom_padding; }

	public boolean isRtlCharAt(int offset) {
		return native_is_char_rtl(layout, offset);
	}

	public float getSecondaryHorizontal(int offset) {
		return native_get_secondary_horizontal(layout, offset);
	}

	public int getLineForVertical(int y) {
		int line = 0;
		while (line < getLineCount() - 1 && y >= tops[line + 1])
			line++;
		return line;
	}

	public int getOffsetForHorizontal(int line, float x) {
		checkLine(line);
		return native_get_offset_for_horizontal(layout, line, x);
	}

	public float getPrimaryHorizontal(int offset) {
		return native_get_primary_horizontal(layout, offset);
	}

	public int getLineForOffset(int offset) {
		return native_get_line_for_offset(layout, offset);
	}

	/** One line more than there are gives the end of the last one. */
	public int getLineTop(int line) {
		return tops[line];
	}

	public final int getLineBottom(int line) {
		checkLine(line);
		return tops[line + 1];
	}

	public float getLineLeft(int line) {
		checkLine(line);
		return native_get_line_left(layout, line);
	}

	public float getLineRight(int line) {
		checkLine(line);
		return native_get_line_right(layout, line);
	}

	public int getLineStart(int line) {
		if (line == getLineCount())
			return text.length();
		checkLine(line);
		return Math.min(native_get_line_start(layout, line), text.length());
	}

	/** Like Android's, it counts the end of a paragraph to its last line. */
	public final int getLineEnd(int line) {
		return getLineStart(line + 1);
	}

	public int getLineVisibleEnd(int line) {
		int start = getLineStart(line);
		int end = getLineEnd(line);
		while (end > start && (text.charAt(end - 1) == '\n' || (line < getLineCount() - 1 && text.charAt(end - 1) == ' ')))
			end--;
		return end;
	}

	public final boolean isSpanned() {
		return text instanceof Spanned;
	}

	public final void increaseWidthTo(int width) {
		if (width < getWidth())
			throw new RuntimeException("cannot decrease width");
		native_set_width(layout, width);
	}

	public final float getSpacingMultiplier() {
		return spacing_mult;
	}

	public final float getSpacingAdd() {
		return spacing_add;
	}

	public void getSelectionPath(int start, int end, Path path) {}

	public final int getParagraphRight(int line) {
		return getWidth();
	}

	public final int getParagraphLeft(int line) {
		return 0;
	}

	public final Alignment getParagraphAlignment(int line) {
		return align;
	}

	public final Alignment getAlignment() {
		return align;
	}

	public int getOffsetToRightOf(int offset) {
		return offset;
	}

	public int getOffsetToLeftOf(int offset) {
		return offset;
	}

	public Directions getLineDirections(int line) {
		checkLine(line);
		return new Directions();
	}

	public boolean getLineContainsTab(int line) {
		return TextUtils.indexOf(text, '\t', getLineStart(line), getLineEnd(line)) >= 0;
	}

	public int getEllipsizedWidth() {
		return getWidth();
	}

	private static native long native_constructor(String text, long paint, int width, boolean rtl, boolean by_paragraph);
	private static native boolean native_is_line_rtl(long layout, int line);
	private static native boolean native_is_char_rtl(long layout, int offset);
	private static native void native_set_span(long layout, int start, int end, long paint, int background);
	private static native void native_set_gap(long layout, int start, int end, int width, int ascent, int descent);
	private static native void native_set_alignment(long layout, int alignment);
	private static native boolean native_set_ellipsize(long layout, int ellipsize_mode, int max_lines);
	private static native void native_set_line_height(long layout, int height);
	private static native void native_level_lines(long layout);
	private static native void native_set_width(long layout, int width);
	private static native int native_get_width(long layout);
	private static native int native_get_line_count(long layout);
	private static native int native_get_line_start(long layout, int line);
	private static native int native_get_line_end(long layout, int line);
	private static native float native_get_line_left(long layout, int line);
	private static native float native_get_line_right(long layout, int line);
	private static native float native_get_line_width(long layout, int line);
	private static native void native_draw(long layout, long snapshot, long paint, int baseline);
	private static native int native_get_line_for_offset(long layout, int offset);
	private static native float native_get_primary_horizontal(long layout, int offset);
	private static native float native_get_secondary_horizontal(long layout, int offset);
	private static native int native_get_offset_for_horizontal(long layout, int line, float x);
	private static native float native_get_desired_width(long layout);
	private static native void native_free(long layout);
}
