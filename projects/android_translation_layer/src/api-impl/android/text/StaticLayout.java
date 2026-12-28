package android.text;

public class StaticLayout extends Layout {

	public StaticLayout(CharSequence source, int bufstart, int bufend,
	                    TextPaint paint, int outerwidth,
	                    Alignment align, TextDirectionHeuristic textDir,
	                    float spacingmult, float spacingadd,
	                    boolean includepad,
	                    TextUtils.TruncateAt ellipsize, int ellipsizedWidth, int maxLines) {
		super(part(source, bufstart, bufend), paint, outerwidth, align, textDir, spacingmult, spacingadd, includepad, ellipsize, ellipsizedWidth, maxLines);
	}

	public StaticLayout(CharSequence source, TextPaint paint, int outerwidth, Alignment align, float spacingmult, float spacingadd, boolean includepad) {
		super(source, paint, outerwidth, align, null, spacingmult, spacingadd, includepad, null, 0, Integer.MAX_VALUE);
	}

	public StaticLayout(CharSequence source, int start, int end, TextPaint paint, int outerwidth, Alignment align, float spacingmult, float spacingadd, boolean includepad, TextUtils.TruncateAt ellipsize, int ellipsizedWidth) {
		super(part(source, start, end), paint, outerwidth, align, null, spacingmult, spacingadd, includepad, ellipsize, ellipsizedWidth, Integer.MAX_VALUE);
	}

	public StaticLayout(CharSequence source, int start, int end, TextPaint paint, int outerwidth, Alignment align, float spacingmult, float spacingadd, boolean includepad) {
		super(part(source, start, end), paint, outerwidth, align, null, spacingmult, spacingadd, includepad, null, 0, Integer.MAX_VALUE);
	}

	private static CharSequence part(CharSequence source, int start, int end) {
		return start == 0 && end == source.length() ? source : source.subSequence(start, end);
	}

	public static class Builder {
		private CharSequence text;
		private TextPaint paint;
		private int width;
		private Alignment align = Alignment.ALIGN_NORMAL;
		private TextDirectionHeuristic text_dir;
		private int max_lines = Integer.MAX_VALUE;
		private TextUtils.TruncateAt ellipsize;
		private int ellipsized_width;
		private float spacing_add = 0;
		private float spacing_mult = 1;
		private boolean include_pad = true;

		public static Builder obtain(CharSequence source, int start, int end, TextPaint paint, int width) {
			Builder builder = new Builder();
			builder.text = part(source, start, end);
			builder.paint = paint;
			builder.width = width;
			builder.ellipsized_width = width;
			return builder;
		}

		public Builder setTextDirection(TextDirectionHeuristic textDir) {
			text_dir = textDir;
			return this;
		}

		public Builder setAlignment(Alignment align) {
			this.align = align;
			return this;
		}

		public Builder setMaxLines(int maxLines) {
			max_lines = maxLines;
			return this;
		}

		public Builder setEllipsize(TextUtils.TruncateAt ellipsize) {
			this.ellipsize = ellipsize;
			return this;
		}

		public Builder setEllipsizedWidth(int ellipsizedWidth) {
			ellipsized_width = ellipsizedWidth;
			return this;
		}

		public Builder setLineSpacing(float add, float mult) {
			spacing_add = add;
			spacing_mult = mult;
			return this;
		}

		public Builder setIncludePad(boolean includepad) {
			include_pad = includepad;
			return this;
		}

		public Builder setBreakStrategy(int strategy) { return this; }

		public Builder setHyphenationFrequency(int hyphenationFrequency) { return this; }

		public Builder setIndents(int[] indents, int[] widths) { return this; }

		public Builder setJustificationMode(int mode) { return this; }

		public StaticLayout build() {
			return new StaticLayout(text, 0, text.length(), paint, width, align, text_dir, spacing_mult, spacing_add, include_pad, ellipsize, ellipsized_width, max_lines);
		}
	}
}
