package android.widget;

import android.annotation.UnsupportedAppUsage;
import android.atl.annotation.Export;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputFilter;
import android.text.Layout;
import android.text.SpannableString;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.SpannedString;
import android.text.StaticLayout;
import android.text.TextDirectionHeuristic;
import android.text.TextDirectionHeuristics;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.text.method.BaseMovementMethod;
import android.text.method.KeyListener;
import android.text.method.MovementMethod;
import android.text.method.TransformationMethod;
import android.text.style.URLSpan;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.ActionMode;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;

public class TextView extends View {
	private static final int LINES = 1;
	private static final int PIXELS = 2;

	private ColorStateList colors = ColorStateList.valueOf(0xff000000);
	private ColorStateList hint_colors;
	private ColorStateList link_colors;
	private int curTextColor;
	private int cur_hint_color;
	private CharSequence text = "";
	private CharSequence hint;
	private TransformationMethod transformation;
	private boolean all_caps;
	private boolean single_line;
	private boolean horizontally_scrolling;
	private final TextPaint paint = new TextPaint();
	private boolean include_padding = true;
	private int break_strategy = 0 /*BREAK_STRATEGY_SIMPLE*/;
	private int hyphenation_frequency = 0 /*HYPHENATION_FREQUENCY_NONE*/;
	private int gravity = Gravity.TOP | Gravity.START;
	private TextUtils.TruncateAt ellipsize;
	private float spacing_add = 0;
	private float spacing_mult = 1;
	private int max = Integer.MAX_VALUE;
	private int max_mode = LINES;
	private int min = 0;
	private int min_mode = LINES;
	private int max_width = Integer.MAX_VALUE;
	private int min_width = 0;

	/** The text or, without one, the hint, as laid out for a width; null when something changed since. */
	private Layout layout;
	private int desired_width = -1; // of the text on one line; negative: not known
	private int layout_width;

	private final Drawable[] drawables = new Drawable[4]; // left, top, right, bottom
	/** given as start and end, and on which sides those were then */
	private boolean drawables_relative, drawables_rtl;
	private int drawable_padding;
	private ColorStateList drawable_tint;
	private int ime_options;

	private OnEditorActionListener onEditorActionListener;
	private ArrayList<TextWatcher> textChangeListeners;

	public TextView(Context context, AttributeSet attrs) {
		this(context, attrs, com.android.internal.R.attr.textViewStyle);
	}

	public TextView(Context context) {
		this(context, null);
	}

	public TextView(Context context, AttributeSet attrs, int defStyleAttr) {
		this(context, attrs, defStyleAttr, 0);
	}

	public TextView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
		super(context, attrs, defStyleAttr, defStyleRes);

		paint.density = getResources().getDisplayMetrics().density;
		haveCustomMeasure = !isGtkWidget();

		TextStyle style = new TextStyle();
		style.size = Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 15, getResources().getDisplayMetrics()));

		TypedArray a = context.obtainStyledAttributes(attrs, com.android.internal.R.styleable.TextView, defStyleAttr, defStyleRes);
		int appearance = a.getResourceId(com.android.internal.R.styleable.TextView_textAppearance, 0);
		if (appearance != 0)
			style.readAppearance(context, appearance);

		boolean single_line = false;
		int ellipsize = 0;
		int style_index = -1;
		Drawable[] around = new Drawable[4];
		Drawable start = null, end = null;
		CharSequence text = "";
		for (int i = 0; i < a.getIndexCount(); i++) {
			int attr = a.getIndex(i);
			switch (attr) {
				case com.android.internal.R.styleable.TextView_text:
					text = a.getText(attr);
					break;
				case com.android.internal.R.styleable.TextView_hint:
					setHint(a.getText(attr));
					break;
				case com.android.internal.R.styleable.TextView_textColor:
					style.color = a.getColorStateList(attr);
					break;
				case com.android.internal.R.styleable.TextView_textColorHint:
					style.hint_color = a.getColorStateList(attr);
					break;
				case com.android.internal.R.styleable.TextView_textColorLink:
					style.link_color = a.getColorStateList(attr);
					break;
				case com.android.internal.R.styleable.TextView_textSize:
					style.size = a.getDimensionPixelSize(attr, style.size);
					break;
				case com.android.internal.R.styleable.TextView_typeface:
				case com.android.internal.R.styleable.TextView_fontFamily:
					style.readFamily(a, com.android.internal.R.styleable.TextView_fontFamily, com.android.internal.R.styleable.TextView_typeface);
					break;
				case com.android.internal.R.styleable.TextView_textStyle:
					style.style = a.getInt(attr, style.style);
					break;
				case com.android.internal.R.styleable.TextView_textFontWeight:
					style.weight = a.getInt(attr, style.weight);
					break;
				case com.android.internal.R.styleable.TextView_textAllCaps:
					style.all_caps = a.getBoolean(attr, false);
					break;
				case com.android.internal.R.styleable.TextView_letterSpacing:
					style.letter_spacing = a.getFloat(attr, 0);
					break;
				case com.android.internal.R.styleable.TextView_gravity:
					setGravity(a.getInt(attr, gravity));
					break;
				case com.android.internal.R.styleable.TextView_singleLine:
					single_line = a.getBoolean(attr, false);
					break;
				case com.android.internal.R.styleable.TextView_scrollHorizontally:
					horizontally_scrolling = a.getBoolean(attr, false);
					break;
				case com.android.internal.R.styleable.TextView_ellipsize:
					ellipsize = a.getInt(attr, 0);
					break;
				case com.android.internal.R.styleable.TextView_maxLines:
					setMaxLines(a.getInt(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_minLines:
					setMinLines(a.getInt(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_lines:
					setLines(a.getInt(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_maxHeight:
					setMaxHeight(a.getDimensionPixelSize(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_minHeight:
					setMinHeight(a.getDimensionPixelSize(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_height:
					setHeight(a.getDimensionPixelSize(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_maxWidth:
					setMaxWidth(a.getDimensionPixelSize(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_minWidth:
					setMinWidth(a.getDimensionPixelSize(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_width:
					setWidth(a.getDimensionPixelSize(attr, -1));
					break;
				case com.android.internal.R.styleable.TextView_includeFontPadding:
					include_padding = a.getBoolean(attr, true);
					break;
				case com.android.internal.R.styleable.TextView_lineSpacingExtra:
					spacing_add = a.getDimensionPixelSize(attr, 0);
					break;
				case com.android.internal.R.styleable.TextView_lineSpacingMultiplier:
					spacing_mult = a.getFloat(attr, 1);
					break;
				case com.android.internal.R.styleable.TextView_drawableLeft:
					around[0] = a.getDrawable(attr);
					break;
				case com.android.internal.R.styleable.TextView_drawableTop:
					around[1] = a.getDrawable(attr);
					break;
				case com.android.internal.R.styleable.TextView_drawableRight:
					around[2] = a.getDrawable(attr);
					break;
				case com.android.internal.R.styleable.TextView_drawableBottom:
					around[3] = a.getDrawable(attr);
					break;
				case com.android.internal.R.styleable.TextView_drawableStart:
					start = a.getDrawable(attr);
					break;
				case com.android.internal.R.styleable.TextView_drawableEnd:
					end = a.getDrawable(attr);
					break;
				case com.android.internal.R.styleable.TextView_drawablePadding:
					drawable_padding = a.getDimensionPixelSize(attr, 0);
					break;
				case com.android.internal.R.styleable.TextView_imeOptions:
					ime_options = a.getInt(attr, 0);
					break;
				case com.android.internal.R.styleable.TextView_drawableTint:
					drawable_tint = a.getColorStateList(attr);
					break;
			}
		}
		int line_height = a.getDimensionPixelSize(com.android.internal.R.styleable.TextView_lineHeight, -1);
		a.recycle();

		style.apply();
		if (line_height >= 0)
			setLineHeight(line_height);
		if (single_line)
			setSingleLine(true);
		if (ellipsize > 0 && ellipsize <= 4)
			setEllipsize(TextUtils.TruncateAt.values()[ellipsize - 1]);
		if (start != null || end != null)
			setCompoundDrawablesRelativeWithIntrinsicBounds(start != null ? start : around[0], around[1], end != null ? end : around[2], around[3]);
		else if (around[0] != null || around[1] != null || around[2] != null || around[3] != null)
			setCompoundDrawablesWithIntrinsicBounds(around[0], around[1], around[2], around[3]);
		setText(text);
	}

	/** What a text appearance says, and the attributes of the view itself after it. */
	private class TextStyle {
		private ColorStateList color, hint_color, link_color;
		private int size = -1;
		private Typeface family;
		private int style = -1;
		private int weight = -1;
		private Boolean all_caps;
		private float letter_spacing = Float.NaN;

		private void readAppearance(Context context, int id) {
			TypedArray a = context.obtainStyledAttributes(id, com.android.internal.R.styleable.TextAppearance);
			if (a.hasValue(com.android.internal.R.styleable.TextAppearance_textColor))
				color = a.getColorStateList(com.android.internal.R.styleable.TextAppearance_textColor);
			if (a.hasValue(com.android.internal.R.styleable.TextAppearance_textColorHint))
				hint_color = a.getColorStateList(com.android.internal.R.styleable.TextAppearance_textColorHint);
			if (a.hasValue(com.android.internal.R.styleable.TextAppearance_textColorLink))
				link_color = a.getColorStateList(com.android.internal.R.styleable.TextAppearance_textColorLink);
			size = a.getDimensionPixelSize(com.android.internal.R.styleable.TextAppearance_textSize, size);
			readFamily(a, com.android.internal.R.styleable.TextAppearance_fontFamily, com.android.internal.R.styleable.TextAppearance_typeface);
			style = a.getInt(com.android.internal.R.styleable.TextAppearance_textStyle, style);
			weight = a.getInt(com.android.internal.R.styleable.TextAppearance_textFontWeight, weight);
			if (a.hasValue(com.android.internal.R.styleable.TextAppearance_textAllCaps))
				all_caps = a.getBoolean(com.android.internal.R.styleable.TextAppearance_textAllCaps, false);
			letter_spacing = a.getFloat(com.android.internal.R.styleable.TextAppearance_letterSpacing, letter_spacing);
			a.recycle();
		}

		private void readFamily(TypedArray a, int family_attr, int typeface_attr) {
			if (a.hasValue(family_attr)) {
				family = a.getFont(family_attr);
				if (family == null)
					family = Typeface.create(a.getString(family_attr), Typeface.NORMAL);
			} else if (a.hasValue(typeface_attr)) {
				int index = a.getInt(typeface_attr, 0);
				family = index == 2 ? Typeface.SERIF : index == 3 ? Typeface.MONOSPACE : Typeface.SANS_SERIF;
			}
		}

		private void apply() {
			if (color != null)
				setTextColor(color);
			if (hint_color != null)
				setHintTextColor(hint_color);
			if (link_color != null)
				setLinkTextColor(link_color);
			if (size >= 0)
				setRawTextSize(size);
			if (family != null || style >= 0 || weight >= 0) {
				Typeface typeface = family != null ? family : getTypeface();
				if (weight >= 0)
					setTypeface(Typeface.create(typeface, weight, style >= 0 && (style & Typeface.ITALIC) != 0));
				else
					setTypeface(typeface, Math.max(style, 0));
			}
			if (all_caps != null)
				setAllCaps(all_caps);
			if (!Float.isNaN(letter_spacing))
				setLetterSpacing(letter_spacing);
		}
	}

	public void setTextAppearance(int appearance) {
		setTextAppearance(getContext(), appearance);
	}

	public void setTextAppearance(Context context, int appearance) {
		TextStyle style = new TextStyle();
		style.readAppearance(context, appearance);
		style.apply();
	}

	/** Text fields and check boxes are GTK's; everything else is drawn here. */
	protected boolean isGtkWidget() {
		return false;
	}

	/** Something about the text changed that may change its size. */
	private void textChanged() {
		if (isGtkWidget())
			return;
		nullLayouts();
		requestLayout();
		invalidate();
	}

	/** What is shown for a text. */
	private CharSequence transform(CharSequence source) {
		if (transformation != null)
			source = transformation.getTransformation(source, this);
		if (all_caps)
			source = toUpperCase(source);
		if (single_line && TextUtils.indexOf(source, '\n') >= 0)
			source = replaceNewlines(source);
		return source;
	}

	private static CharSequence toUpperCase(CharSequence source) {
		String upper = source.toString().toUpperCase();
		return upper.length() == source.length() ? withSpansOf(source, upper) : upper;
	}

	private static CharSequence replaceNewlines(CharSequence source) {
		return withSpansOf(source, source.toString().replace('\n', ' '));
	}

	private static CharSequence withSpansOf(CharSequence source, String text) {
		if (!(source instanceof Spanned))
			return text;
		SpannableString result = new SpannableString(text);
		TextUtils.copySpansFrom((Spanned)source, 0, source.length(), Object.class, result, 0);
		return result;
	}

	private boolean showsHint() {
		return text.length() == 0 && hint != null && hint.length() > 0;
	}

	private CharSequence shownText() {
		return showsHint() ? hint : transform(text);
	}

	private int desiredWidth() {
		if (desired_width < 0)
			desired_width = (int)Math.ceil(Layout.getDesiredWidth(shownText(), paint));
		return desired_width;
	}

	private Layout layoutFor(int width) {
		width = Math.max(width, 0);
		if (layout != null && layout_width == width)
			return layout;
		CharSequence shown = shownText();
		layout_width = width;
		// what doesn't fit is cut off by the view
		int text_width = horizontally_scrolling && ellipsize == null ? Math.max(width, desiredWidth()) : width;
		// a text that would run through the view shows its start
		TextUtils.TruncateAt cut = ellipsize == TextUtils.TruncateAt.MARQUEE ? TextUtils.TruncateAt.END : ellipsize;
		layout = new StaticLayout(shown, 0, shown.length(), paint, text_width, getLayoutAlignment(), getTextDirectionHeuristic(), spacing_mult, spacing_add,
		                          include_padding, cut, text_width, single_line ? 1 : max_mode == LINES ? max : Integer.MAX_VALUE);
		return layout;
	}

	private int heightOfText(Layout layout) {
		int height = layout.getHeight();
		if (max_mode == LINES && layout.getLineCount() > max)
			height = layout.getLineTop(max);
		return height;
	}

	private int desiredHeight(Layout layout) {
		int height = heightOfText(layout);
		height = Math.max(height, Math.max(heightOf(drawables[0]), heightOf(drawables[2])));
		height += getCompoundPaddingTop() + getCompoundPaddingBottom();
		if (max_mode == PIXELS)
			height = Math.min(height, max);
		if (min_mode == PIXELS)
			height = Math.max(height, min);
		else if (layout.getLineCount() < min)
			height += getLineHeight() * (min - layout.getLineCount());
		return Math.max(height, getSuggestedMinimumHeight());
	}

	@Override
	protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
		if (isGtkWidget()) {
			super.onMeasure(widthMeasureSpec, heightMeasureSpec);
			return;
		}
		int width = MeasureSpec.getSize(widthMeasureSpec);
		int padding = getCompoundPaddingLeft() + getCompoundPaddingRight();
		if (MeasureSpec.getMode(widthMeasureSpec) != MeasureSpec.EXACTLY) {
			int desired = desiredWidth();
			desired = Math.max(desired, Math.max(widthOf(drawables[1]), widthOf(drawables[3])));
			desired = Math.max(Math.min(desired + padding, max_width), min_width);
			desired = Math.max(desired, getSuggestedMinimumWidth());
			width = MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.AT_MOST ? Math.min(desired, width) : desired;
		}
		Layout layout = layoutFor(width - padding);
		int height = MeasureSpec.getSize(heightMeasureSpec);
		if (MeasureSpec.getMode(heightMeasureSpec) != MeasureSpec.EXACTLY) {
			int desired = desiredHeight(layout);
			height = MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.AT_MOST ? Math.min(desired, height) : desired;
		}
		setMeasuredDimension(width, height);
	}

	/** Where the text starts below the top padding. */
	private int verticalOffset(int text_height) {
		int space = getHeight() - getCompoundPaddingTop() - getCompoundPaddingBottom() - text_height;
		switch (gravity & Gravity.VERTICAL_GRAVITY_MASK) {
			case Gravity.TOP:
				return 0;
			case Gravity.BOTTOM:
				return Math.max(space, 0);
			default:
				return Math.max(space, 0) >> 1;
		}
	}

	@Override
	public void onDraw(Canvas canvas) {
		if (isGtkWidget()) {
			super.onDraw(canvas);
			return;
		}
		int left = getCompoundPaddingLeft();
		int top = getCompoundPaddingTop();
		int width = getWidth() - left - getCompoundPaddingRight();
		int height = getHeight() - top - getCompoundPaddingBottom();
		drawAround(canvas, 0, paddingLeft, top + (height - heightOf(drawables[0])) / 2);
		drawAround(canvas, 1, left + (width - widthOf(drawables[1])) / 2, paddingTop);
		drawAround(canvas, 2, getWidth() - paddingRight - widthOf(drawables[2]), top + (height - heightOf(drawables[2])) / 2);
		drawAround(canvas, 3, left + (width - widthOf(drawables[3])) / 2, getHeight() - paddingBottom - heightOf(drawables[3]));

		Layout layout = layoutFor(width);
		paint.setColor(showsHint() ? cur_hint_color : curTextColor);
		int text_height = heightOfText(layout);
		canvas.save();
		if (layout.getWidth() > width || text_height < layout.getHeight())
			canvas.clipRect(left, 0, left + width, top + Math.max(Math.min(text_height, height), 0));
		canvas.translate(left, top + verticalOffset(text_height));
		layout.draw(canvas);
		canvas.restore();
	}

	private void drawAround(Canvas canvas, int side, int x, int y) {
		if (drawables[side] == null)
			return;
		canvas.save();
		canvas.translate(x, y);
		drawables[side].draw(canvas);
		canvas.restore();
	}

	private static int widthOf(Drawable drawable) {
		return drawable != null ? drawable.getBounds().width() : 0;
	}

	private static int heightOf(Drawable drawable) {
		return drawable != null ? drawable.getBounds().height() : 0;
	}

	@Override
	public int getBaseline() {
		if (layout == null || isGtkWidget())
			return super.getBaseline();
		return getCompoundPaddingTop() + verticalOffset(heightOfText(layout)) + layout.getLineBaseline(0);
	}

	public void setText(int resId) {
		setText(getContext().getResources().getText(resId));
	}

	public void setText(CharSequence text) {
		setText(text, BufferType.NORMAL);
	}

	public void setText(CharSequence text, BufferType type) {
		if (text == null)
			text = "";
		if (type == BufferType.EDITABLE)
			text = new SpannableStringBuilder(text);
		else if (type == BufferType.SPANNABLE)
			text = new SpannableString(text);
		else if (text instanceof Spanned)
			text = new SpannedString(text); // whoever has the original may change it
		if (text.equals(this.text) && !(text instanceof Spanned) && type == BufferType.NORMAL)
			return;
		CharSequence old = this.text;
		if (textChangeListeners != null) {
			for (TextWatcher listener : textChangeListeners)
				listener.beforeTextChanged(old, 0, old.length(), text.length());
		}
		this.text = text;
		showNewText();
		tellTextChanged(old.length());
	}

	private void showNewText() {
		int height = layout != null ? layout.getHeight() : -1;
		ViewGroup.LayoutParams params = getLayoutParams();
		if (height < 0 || isLayoutRequested() || params == null || params.width == ViewGroup.LayoutParams.WRAP_CONTENT) {
			textChanged();
			return;
		}
		nullLayouts();
		if (layoutFor(layout_width).getHeight() != height)
			requestLayout();
		invalidate();
	}

	public void setText(char[] text, int start, int len) {
		setText(new String(text, start, len));
	}

	public final void append(CharSequence text) {
		append(text, 0, text.length());
	}

	public void append(CharSequence text, int start, int end) {
		setText(SpannableStringBuilder.valueOf(this.text).append(text, start, end));
	}

	public void setTextSize(int unit, float size) {
		setRawTextSize(TypedValue.applyDimension(unit, size, getResources().getDisplayMetrics()));
	}

	public void setTextSize(float size) {
		setTextSize(TypedValue.COMPLEX_UNIT_SP, size);
	}

	private void setRawTextSize(float size) {
		if (size != paint.getTextSize()) {
			paint.setTextSize(size);
			textChanged();
		}
	}

	private native void native_setTextColor(long widget, int color);
	public void setTextColor(int color) {
		colors = ColorStateList.valueOf(color);
		updateTextColors();
	}
	public void setTextColor(ColorStateList colors) {
		if (colors != null) {
			this.colors = colors;
			updateTextColors();
		}
	}

	/* Copyright (C) 2006 The Android Open Source Project */
	private void updateTextColors() {
		final int[] drawableState = getDrawableState();
		int color = colors.getColorForState(drawableState, 0);
		if (link_colors != null)
			paint.linkColor = link_colors.getColorForState(drawableState, 0);
		int hint_color = hint_colors != null ? hint_colors.getColorForState(drawableState, 0) : color;
		if (color != curTextColor || hint_color != cur_hint_color) {
			curTextColor = color;
			cur_hint_color = hint_color;
			if (isGtkWidget())
				native_setTextColor(widget, color);
			else
				invalidate();
		}
	}

	@Override
	/* Copyright (C) 2006 The Android Open Source Project */
	protected void drawableStateChanged() {
		super.drawableStateChanged();

		if (colors != null && colors.isStateful() || hint_colors != null && hint_colors.isStateful()) {
			updateTextColors();
		}

		final int[] state = getDrawableState();
		for (Drawable dr : drawables) {
			if (dr != null && dr.isStateful() && dr.setState(state)) {
				invalidateDrawable(dr);
			}
		}
	}

	public void setTypeface(Typeface tf, int style) {
		if (style > 0) {
			tf = Typeface.create(tf, style);
			int missing = style & ~tf.getStyle();
			paint.setFakeBoldText((missing & Typeface.BOLD) != 0);
			paint.setTextSkewX((missing & Typeface.ITALIC) != 0 ? -0.25f : 0);
		} else {
			paint.setFakeBoldText(false);
			paint.setTextSkewX(0);
		}
		setTypeface(tf);
	}

	public void setTypeface(Typeface tf) {
		if (tf != paint.getTypeface()) {
			paint.setTypeface(tf);
			textChanged();
		}
	}

	public void setLineSpacing(float add, float mult) {
		if (add != spacing_add || mult != spacing_mult) {
			spacing_add = add;
			spacing_mult = mult;
			textChanged();
		}
	}

	public void setLineHeight(int height) {
		setLineSpacing(height - paint.getFontMetricsInt(null), 1);
	}

	public final void setLinksClickable(boolean whether) {}

	public void setInputType(int type) {}
	public void setFilters(InputFilter[] filters) {}
	public void setCursorVisible(boolean visible) {}
	public void setImeOptions(int imeOptions) {
		ime_options = imeOptions;
	}

	public final ColorStateList getTextColors() { return colors; }
	public static ColorStateList getTextColors(Context context, TypedArray attrs) { return new ColorStateList(new int[][] {new int[0]}, new int[1]); }

	public TextPaint getPaint() {
		return paint;
	}

	public void addTextChangedListener(TextWatcher watcher) {
		if (textChangeListeners == null)
			textChangeListeners = new ArrayList<>();
		textChangeListeners.add(watcher);
	}

	public void removeTextChangedListener(TextWatcher watcher) {
		if (textChangeListeners != null)
			textChangeListeners.remove(watcher);
	}

	public void setOnEditorActionListener(TextView.OnEditorActionListener l) {
		onEditorActionListener = l;
	}

	protected void onTextChanged(CharSequence text, int start, int lengthBefore, int lengthAfter) {}

	private void tellTextChanged(int length_before) {
		onTextChanged(text, 0, length_before, text.length());
		if (textChangeListeners == null)
			return;
		if (!(text instanceof Editable)) // what the listeners get may be changed by them
			text = new SpannableStringBuilder(text);
		for (TextWatcher listener : new ArrayList<>(textChangeListeners))
			listener.onTextChanged(text, 0, length_before, text.length());
		for (TextWatcher listener : new ArrayList<>(textChangeListeners))
			listener.afterTextChanged((Editable)text);
	}

	public void onEditorAction(int actionCode) {
		if (onEditorActionListener != null) {
			KeyEvent keyEvent = new KeyEvent(3 /* IME_ACTION_SEARCH */, KeyEvent.KEYCODE_ENTER);
			onEditorActionListener.onEditorAction(this, actionCode, keyEvent);
		}
	}

	public TransformationMethod getTransformationMethod() {
		return transformation;
	}

	public void setHintTextColor(ColorStateList colors) {
		hint_colors = colors;
		updateTextColors();
	}

	public void setHintTextColor(int color) {
		setHintTextColor(ColorStateList.valueOf(color));
	}

	public final ColorStateList getHintTextColors() {
		return hint_colors;
	}

	public void setLinkTextColor(ColorStateList colors) {
		link_colors = colors;
		updateTextColors();
	}

	public void setLinkTextColor(int color) {
		setLinkTextColor(ColorStateList.valueOf(color));
	}

	public void setSingleLine() {
		setSingleLine(true);
	}

	public void setSingleLine(boolean singleLine) {
		single_line = singleLine;
		horizontally_scrolling = singleLine;
		setLines(singleLine ? 1 : Integer.MAX_VALUE, singleLine ? min : 0);
	}

	public void setSelection(int i) {}
	public void setSelection(int i, int j) {}

	public int getSelectionStart() {
		return 0;
	}

	public int getSelectionEnd() {
		return 0;
	}

	public void setEllipsize(TextUtils.TruncateAt truncateAt) {
		if (ellipsize != truncateAt) {
			ellipsize = truncateAt;
			textChanged();
		}
	}

	public void setMaxLines(int maxLines) {
		max = maxLines;
		max_mode = LINES;
		textChanged();
	}

	public void setMinLines(int minLines) {
		min = minLines;
		min_mode = LINES;
		textChanged();
	}

	public void setLines(int lines) {
		setLines(lines, lines);
	}

	private void setLines(int max, int min) {
		this.max = max;
		this.min = min;
		max_mode = min_mode = LINES;
		textChanged();
	}

	public void setMaxHeight(int maxHeight) {
		max = maxHeight;
		max_mode = PIXELS;
		textChanged();
	}

	public void setMinHeight(int minHeight) {
		min = minHeight;
		min_mode = PIXELS;
		textChanged();
	}

	public void setHeight(int height) {
		max = min = height;
		max_mode = min_mode = PIXELS;
		textChanged();
	}

	public void setMaxWidth(int maxWidth) {
		max_width = maxWidth;
		textChanged();
	}

	public void setMinWidth(int minWidth) {
		min_width = minWidth;
		textChanged();
	}

	public void setWidth(int width) {
		max_width = min_width = width;
		textChanged();
	}

	public int getMaxLines() {
		return max_mode == LINES ? max : -1;
	}

	public int getMinLines() {
		return min_mode == LINES ? min : -1;
	}

	public int getMaxHeight() {
		return max_mode == PIXELS ? max : -1;
	}

	public int getMinHeight() {
		return min_mode == PIXELS ? min : -1;
	}

	public int getMaxWidth() {
		return max_width;
	}

	public int getMinWidth() {
		return min_width;
	}

	public Typeface getTypeface() {
		return paint.getTypeface();
	}

	public float getTextSize() {
		return paint.getTextSize();
	}

	public void setGravity(int gravity) {
		if ((gravity & Gravity.RELATIVE_HORIZONTAL_GRAVITY_MASK) == 0)
			gravity |= Gravity.START;
		if ((gravity & Gravity.VERTICAL_GRAVITY_MASK) == 0)
			gravity |= Gravity.TOP;
		if (gravity != this.gravity) {
			this.gravity = gravity;
			layout = null;
			invalidate();
		}
	}

	public int getGravity() {
		return gravity;
	}

	@Override
	public void setTextAlignment(int textAlignment) {
		super.setTextAlignment(textAlignment);
		layout = null;
		invalidate();
	}

	public int getCompoundPaddingLeft() {
		return paddingLeft + (drawables[0] != null ? widthOf(drawables[0]) + drawable_padding : 0);
	}

	public int getCompoundPaddingTop() {
		return paddingTop + (drawables[1] != null ? heightOf(drawables[1]) + drawable_padding : 0);
	}

	public int getCompoundPaddingRight() {
		return paddingRight + (drawables[2] != null ? widthOf(drawables[2]) + drawable_padding : 0);
	}

	public int getCompoundPaddingBottom() {
		return paddingBottom + (drawables[3] != null ? heightOf(drawables[3]) + drawable_padding : 0);
	}

	public int getCompoundPaddingStart() {
		return isLayoutRtl() ? getCompoundPaddingRight() : getCompoundPaddingLeft();
	}

	public int getCompoundPaddingEnd() {
		return isLayoutRtl() ? getCompoundPaddingLeft() : getCompoundPaddingRight();
	}

	public CharSequence getText() {
		return text;
	}

	public void setCompoundDrawablePadding(int pad) {
		if (drawable_padding != pad) {
			drawable_padding = pad;
			textChanged();
		}
	}

	public int getCompoundDrawablePadding() {
		return drawable_padding;
	}

	public void setCompoundDrawables(Drawable left, Drawable top, Drawable right, Drawable bottom) {
		drawables_relative = false;
		for (Drawable old : drawables) {
			if (old != null)
				old.setCallback(null);
		}
		drawables[0] = left;
		drawables[1] = top;
		drawables[2] = right;
		drawables[3] = bottom;
		int[] state = getDrawableState();
		for (Drawable drawable : drawables) {
			if (drawable == null)
				continue;
			drawable.setCallback(this);
			if (drawable.isStateful())
				drawable.setState(state);
		}
		tintDrawables();
		textChanged();
	}

	public void setCompoundDrawablesWithIntrinsicBounds(Drawable left, Drawable top, Drawable right, Drawable bottom) {
		for (Drawable drawable : new Drawable[] {left, top, right, bottom}) {
			if (drawable != null)
				drawable.setBounds(0, 0, drawable.getIntrinsicWidth(), drawable.getIntrinsicHeight());
		}
		setCompoundDrawables(left, top, right, bottom);
	}

	public void setCompoundDrawablesWithIntrinsicBounds(int left, int top, int right, int bottom) {
		setCompoundDrawablesWithIntrinsicBounds(drawableOf(left), drawableOf(top), drawableOf(right), drawableOf(bottom));
	}

	public void setCompoundDrawablesRelative(Drawable start, Drawable top, Drawable end, Drawable bottom) {
		setCompoundDrawables(isLayoutRtl() ? end : start, top, isLayoutRtl() ? start : end, bottom);
		drawables_relative = true;
		drawables_rtl = isLayoutRtl();
	}

	public void setCompoundDrawablesRelativeWithIntrinsicBounds(int start, int top, int end, int bottom) {
		setCompoundDrawablesRelativeWithIntrinsicBounds(drawableOf(start), drawableOf(top), drawableOf(end), drawableOf(bottom));
	}

	public void setCompoundDrawablesRelativeWithIntrinsicBounds(Drawable start, Drawable top, Drawable end, Drawable bottom) {
		setCompoundDrawablesWithIntrinsicBounds(isLayoutRtl() ? end : start, top, isLayoutRtl() ? start : end, bottom);
		drawables_relative = true;
		drawables_rtl = isLayoutRtl();
	}

	@Override
	public void onRtlPropertiesChanged(int layoutDirection) {
		layout = null;
		if (drawables_relative && drawables_rtl != isLayoutRtl())
			setCompoundDrawablesRelative(drawables[drawables_rtl ? 2 : 0], drawables[1], drawables[drawables_rtl ? 0 : 2], drawables[3]);
	}

	private Drawable drawableOf(int id) {
		return id != 0 ? getContext().getDrawable(id) : null;
	}

	public Drawable[] getCompoundDrawables() {
		return drawables.clone();
	}

	public Drawable[] getCompoundDrawablesRelative() {
		return new Drawable[] {drawables[isLayoutRtl() ? 2 : 0], drawables[1], drawables[isLayoutRtl() ? 0 : 2], drawables[3]};
	}

	public void setCompoundDrawableTintList(ColorStateList tint) {
		drawable_tint = tint;
		tintDrawables();
		invalidate();
	}

	public ColorStateList getCompoundDrawableTintList() {
		return drawable_tint;
	}

	private void tintDrawables() {
		if (drawable_tint == null)
			return;
		for (int i = 0; i < drawables.length; i++) {
			if (drawables[i] == null)
				continue;
			drawables[i] = drawables[i].mutate();
			drawables[i].setTintList(drawable_tint);
		}
	}

	public void setAllCaps(boolean allCaps) {
		if (all_caps != allCaps) {
			all_caps = allCaps;
			textChanged();
		}
	}

	public boolean isAllCaps() {
		return all_caps;
	}

	public final void setAutoLinkMask(int mask) {}

	public void setEditableFactory(Editable.Factory factory) {}

	public KeyListener getKeyListener() { return null; }

	public int getInputType() { return 0; }

	public final void setTransformationMethod(TransformationMethod method) {
		transformation = method;
		textChanged();
	}

	public InputFilter[] getFilters() { return new InputFilter[0]; }


	public int getLineCount() {
		return layout != null ? layout.getLineCount() : 0;
	}

	public URLSpan[] getUrls() { return new URLSpan[0]; }

	public void setMovementMethod(MovementMethod method) {}

	public void setTextIsSelectable(boolean selectable) {}

	public MovementMethod getMovementMethod() {
		return new BaseMovementMethod();
	}

	public CharSequence getHint() {
		return hint;
	}

	public void setHorizontallyScrolling(boolean whether) {
		if (horizontally_scrolling != whether) {
			horizontally_scrolling = whether;
			textChanged();
		}
	}

	public boolean getHorizontallyScrolling() {
		return horizontally_scrolling;
	}

	public static interface OnEditorActionListener {
		@Export
		public abstract boolean onEditorAction(TextView v, int actionId, KeyEvent event);
	}

	public static enum BufferType {
		EDITABLE,
		NORMAL,
		SPANNABLE,
	}

	public Layout getLayout() {
		return layout;
	}

	public int getCurrentTextColor() {
		return curTextColor;
	}

	public void setHint(int resId) {
		setHint(getContext().getResources().getText(resId));
	}

	public float getLetterSpacing() {
		return paint.getLetterSpacing();
	}

	public boolean getLinksClickable() { return true; }

	public boolean isTextSelectable() { return true; }

	public void setHint(CharSequence hint) {
		this.hint = hint;
		if (text.length() == 0)
			textChanged();
	}

	public int length() {
		return getText().length();
	}

	public void setHighlightColor(int color) {}

	public Editable getEditableText() {
		return new SpannableStringBuilder(getText());
	}

	public void nullLayouts() {
		layout = null;
		desired_width = -1;
	}

	public void setCustomSelectionActionModeCallback(ActionMode.Callback actionModeCallback) {}

	public int getExtendedPaddingTop() {
		return getCompoundPaddingTop();
	}

	public void setRawInputType(int type) {}

	public TextUtils.TruncateAt getEllipsize() {
		return ellipsize;
	}

	public void setSelectAllOnFocus(boolean selectAllOnFocus) {}

	public int getPaintFlags() {
		return paint.getFlags();
	}

	public void setPaintFlags(int flags) {
		if (paint.getFlags() != flags) {
			paint.setFlags(flags);
			textChanged();
		}
	}

	public int getLineHeight() {
		return Math.round(paint.getFontMetricsInt(null) * spacing_mult + spacing_add);
	}

	public int getAutoSizeStepGranularity() {
		return -1;
	}

	public void setAutoSizeTextTypeUniformWithPresetSizes(int[] presetSizes, int unit) {}

	public int getHyphenationFrequency() {
		return hyphenation_frequency;
	}

	public void setHyphenationFrequency(int hyphenationFrequency) {
		hyphenation_frequency = hyphenationFrequency;
	}

	public boolean getIncludeFontPadding() { return include_padding; }

	public void setIncludeFontPadding(boolean includePadding) {
		if (include_padding != includePadding) {
			include_padding = includePadding;
			textChanged();
		}
	}

	public float getLineSpacingExtra() {
		return spacing_add;
	}

	public float getLineSpacingMultiplier() {
		return spacing_mult;
	}

	public TextDirectionHeuristic getTextDirectionHeuristic() {
		switch (getTextDirection()) {
			case TEXT_DIRECTION_ANY_RTL:
				return TextDirectionHeuristics.ANYRTL_LTR;
			case TEXT_DIRECTION_LTR:
				return TextDirectionHeuristics.LTR;
			case TEXT_DIRECTION_RTL:
				return TextDirectionHeuristics.RTL;
			case TEXT_DIRECTION_LOCALE:
				return TextDirectionHeuristics.LOCALE;
			case TEXT_DIRECTION_FIRST_STRONG_LTR:
				return TextDirectionHeuristics.FIRSTSTRONG_LTR;
			case TEXT_DIRECTION_FIRST_STRONG_RTL:
				return TextDirectionHeuristics.FIRSTSTRONG_RTL;
			default:
				return isLayoutRtl() ? TextDirectionHeuristics.FIRSTSTRONG_RTL : TextDirectionHeuristics.FIRSTSTRONG_LTR;
		}
	}

	@Override
	public void setTextDirection(int textDirection) {
		super.setTextDirection(textDirection);
		layout = null;
		invalidate();
	}

	public Bundle getInputExtras(boolean key) {
		return new Bundle();
	}

	public void setError(CharSequence error) {
		System.out.println("ERROR: " + error);
	}

	public int getTotalPaddingLeft() {
		return getCompoundPaddingLeft();
	}

	public int getTotalPaddingTop() {
		return getCompoundPaddingTop();
	}

	public int getTotalPaddingRight() {
		return getCompoundPaddingRight();
	}

	public int getTotalPaddingBottom() {
		return getCompoundPaddingBottom();
	}

	public int getImeOptions() {
		return ime_options;
	}

	public void setShadowLayer(float radius, float dx, float dy, int color) {}

	public int getBreakStrategy() {
		return break_strategy;
	}

	public void setBreakStrategy(int strategy) {
		break_strategy = strategy;
	}

	public void clearComposingText() {}

	public void setKeyListener(KeyListener keyListener) {}

	public int getAutoLinkMask() { return 0; }

	public void setFreezesText(boolean freezesText) {}

	public void setLetterSpacing(float letterSpacing) {
		if (paint.getLetterSpacing() != letterSpacing) {
			paint.setLetterSpacing(letterSpacing);
			textChanged();
		}
	}

	public void setMarqueeRepeatLimit(int marqueeLimit) {}

	public void setShowSoftInputOnFocus(boolean showSoftInputOnFocus) {}

	public void setCustomInsertionActionModeCallback(ActionMode.Callback actionModeCallback) {}

	public int getJustificationMode() {
		return 0; // JUSTIFICATION_MODE_NONE
	}

	public void setImeActionLabel(CharSequence label, int actionId) {}

	public int getExtendedPaddingBottom() {
		return getCompoundPaddingBottom();
	}

	public boolean hasSelection() { return false; }

	@UnsupportedAppUsage /* androidx ACTVAutoSizeHelper seems to love this */
	/* Copyright (C) 2006 The Android Open Source Project */
	private Layout.Alignment getLayoutAlignment() {
		Layout.Alignment alignment;
		switch (getTextAlignment()) {
			case TEXT_ALIGNMENT_GRAVITY:
				switch (gravity & Gravity.RELATIVE_HORIZONTAL_GRAVITY_MASK) {
					case Gravity.START:
						alignment = Layout.Alignment.ALIGN_NORMAL;
						break;
					case Gravity.END:
						alignment = Layout.Alignment.ALIGN_OPPOSITE;
						break;
					case Gravity.LEFT:
						alignment = Layout.Alignment.ALIGN_LEFT;
						break;
					case Gravity.RIGHT:
						alignment = Layout.Alignment.ALIGN_RIGHT;
						break;
					case Gravity.CENTER_HORIZONTAL:
						alignment = Layout.Alignment.ALIGN_CENTER;
						break;
					default:
						alignment = Layout.Alignment.ALIGN_NORMAL;
						break;
				}
				break;
			case TEXT_ALIGNMENT_TEXT_START:
				alignment = Layout.Alignment.ALIGN_NORMAL;
				break;
			case TEXT_ALIGNMENT_TEXT_END:
				alignment = Layout.Alignment.ALIGN_OPPOSITE;
				break;
			case TEXT_ALIGNMENT_CENTER:
				alignment = Layout.Alignment.ALIGN_CENTER;
				break;
			case TEXT_ALIGNMENT_VIEW_START:
				alignment = (getLayoutDirection() == LAYOUT_DIRECTION_RTL) ? Layout.Alignment.ALIGN_RIGHT : Layout.Alignment.ALIGN_LEFT;
				break;
			case TEXT_ALIGNMENT_VIEW_END:
				alignment = (getLayoutDirection() == LAYOUT_DIRECTION_RTL) ? Layout.Alignment.ALIGN_LEFT : Layout.Alignment.ALIGN_RIGHT;
				break;
			case TEXT_ALIGNMENT_INHERIT:
				// This should never happen as we have already resolved the text alignment
				// but better safe than sorry so we just fall through
			default:
				alignment = Layout.Alignment.ALIGN_NORMAL;
				break;
		}
		return alignment;
	}
}
