package android.widget;

import android.R;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.SystemClock;
import android.util.AttributeSet;
import android.view.View;
import android.view.animation.Interpolator;
import android.view.animation.PathInterpolator;

public class ProgressBar extends View {

	private static final int MAX_LEVEL = 10000;

	/* one turn of Material's spinner, in milliseconds */
	private static final int SPINNER_CYCLE = 1333;
	private static final Interpolator spinner_pace = new PathInterpolator(0.4f, 0, 0.2f, 1);

	protected int max;
	protected int progress;
	private int secondary_progress;
	private boolean indeterminate;
	private boolean only_indeterminate;
	private Drawable indeterminateDrawable;
	private Drawable progressDrawable;
	private int min_width;
	private int max_width;
	private int min_height;
	private int max_height;
	private boolean mirror_for_rtl;
	private Paint spinner;

	public ProgressBar(Context context) {
		this(context, null);
	}

	public ProgressBar(Context context, AttributeSet attrs) {
		this(context, attrs, R.attr.progressBarStyle);
	}

	public ProgressBar(Context context, AttributeSet attrs, int defStyle) {
		this(context, attrs, defStyle, 0);
	}

	public ProgressBar(Context context, AttributeSet attrs, int defStyle, int defStyleRes) {
		super(context, attrs, defStyle, defStyleRes);
		TypedArray a = context.obtainStyledAttributes(attrs, com.android.internal.R.styleable.ProgressBar, defStyle, defStyleRes);
		min_width = a.getDimensionPixelSize(com.android.internal.R.styleable.ProgressBar_minWidth, 24);
		max_width = a.getDimensionPixelSize(com.android.internal.R.styleable.ProgressBar_maxWidth, 48);
		min_height = a.getDimensionPixelSize(com.android.internal.R.styleable.ProgressBar_minHeight, 24);
		max_height = a.getDimensionPixelSize(com.android.internal.R.styleable.ProgressBar_maxHeight, 48);
		mirror_for_rtl = a.getBoolean(com.android.internal.R.styleable.ProgressBar_mirrorForRtl, false);
		max = a.getInt(com.android.internal.R.styleable.ProgressBar_max, 100);
		progress = a.getInt(com.android.internal.R.styleable.ProgressBar_progress, 0);
		secondary_progress = a.getInt(com.android.internal.R.styleable.ProgressBar_secondaryProgress, 0);
		only_indeterminate = a.getBoolean(com.android.internal.R.styleable.ProgressBar_indeterminateOnly, false);
		indeterminate = only_indeterminate || a.getBoolean(com.android.internal.R.styleable.ProgressBar_indeterminate, false);
		setIndeterminateDrawable(a.getDrawable(com.android.internal.R.styleable.ProgressBar_indeterminateDrawable));
		setProgressDrawable(a.getDrawable(com.android.internal.R.styleable.ProgressBar_progressDrawable));
		ColorStateList tint = a.getColorStateList(com.android.internal.R.styleable.ProgressBar_indeterminateTint);
		a.recycle();

		a = context.obtainStyledAttributes(new int[] {com.android.internal.R.attr.colorControlActivated});
		spinner = new Paint(Paint.ANTI_ALIAS_FLAG);
		spinner.setStyle(Paint.Style.STROKE);
		spinner.setColor(tint != null ? tint.getDefaultColor() : a.getColor(0, 0xffffffff));
		a.recycle();
	}

	/** Whether GTK draws this bar. */
	protected boolean isGtkWidget() {
		return false;
	}

	@Override
	protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
		if (isGtkWidget()) {
			super.onMeasure(widthMeasureSpec, heightMeasureSpec);
			return;
		}
		Drawable drawable = indeterminate ? indeterminateDrawable : progressDrawable;
		int width = drawable != null ? drawable.getIntrinsicWidth() : 0;
		int height = drawable != null ? drawable.getIntrinsicHeight() : 0;
		width = Math.max(min_width, Math.min(max_width, width)) + paddingLeft + paddingRight;
		height = Math.max(min_height, Math.min(max_height, height)) + paddingTop + paddingBottom;
		setMeasuredDimension(resolveSizeAndState(width, widthMeasureSpec, 0), resolveSizeAndState(height, heightMeasureSpec, 0));
	}

	@Override
	public void onDraw(Canvas canvas) {
		if (isGtkWidget()) {
			super.onDraw(canvas);
			return;
		}
		int width = getWidth() - paddingLeft - paddingRight;
		int height = getHeight() - paddingTop - paddingBottom;
		canvas.save();
		canvas.translate(paddingLeft, paddingTop);
		if (indeterminate) {
			drawSpinner(canvas, width, height);
		} else if (progressDrawable != null) {
			if (mirror_for_rtl && isLayoutRtl()) {
				canvas.translate(width, 0);
				canvas.scale(-1, 1);
			}
			progressDrawable.setBounds(0, 0, width, height);
			progressDrawable.draw(canvas);
		}
		canvas.restore();
	}

	/** Material's spinner. Android has it as an animated vector, which this layer can't play. */
	private void drawSpinner(Canvas canvas, int width, int height) {
		long time = SystemClock.uptimeMillis();
		float phase = (time % SPINNER_CYCLE) / (float)SPINNER_CYCLE;
		float end = 0.75f * spinner_pace.getInterpolation(Math.min(phase * 2, 1));
		float start = 0.75f * spinner_pace.getInterpolation(Math.max(phase * 2 - 1, 0));
		float turn = phase * 0.25f + (time % (SPINNER_CYCLE * 5)) / (SPINNER_CYCLE * 5f) * 2;
		float size = Math.min(width, height);
		float radius = size * 18 / 48;
		spinner.setStrokeWidth(size * 4 / 48);
		RectF circle = new RectF(width / 2f - radius, height / 2f - radius, width / 2f + radius, height / 2f + radius);
		canvas.drawArc(circle, (start + turn) * 360 - 90, Math.max(end - start, 0.01f) * 360, false, spinner);
		postInvalidateOnAnimation();
	}

	@Override
	protected void drawableStateChanged() {
		super.drawableStateChanged();
		if (progressDrawable != null && progressDrawable.isStateful())
			progressDrawable.setState(getDrawableState());
	}

	private void setLevel(int id, int value) {
		if (progressDrawable == null)
			return;
		int level = max > 0 ? (int)((long)value * MAX_LEVEL / max) : 0;
		Drawable layer = progressDrawable instanceof LayerDrawable ? ((LayerDrawable)progressDrawable).findDrawableByLayerId(id) : null;
		if (layer != null)
			layer.setLevel(level);
		else if (id == R.id.progress)
			progressDrawable.setLevel(level);
		invalidate();
	}

	private void updateLevels() {
		setLevel(R.id.secondaryProgress, secondary_progress);
		setLevel(R.id.progress, progress);
	}

	public boolean isIndeterminate() {
		return indeterminate;
	}

	public void setIndeterminate(boolean indeterminate) {
		this.indeterminate = only_indeterminate || indeterminate;
		invalidate();
	}

	public Drawable getProgressDrawable() {
		return progressDrawable;
	}

	public void setProgressDrawable(Drawable progressDrawable) {
		if (this.progressDrawable != null)
			this.progressDrawable.setCallback(null);
		this.progressDrawable = progressDrawable;
		if (progressDrawable != null) {
			progressDrawable.setCallback(this);
			if (progressDrawable.isStateful())
				progressDrawable.setState(getDrawableState());
		}
		updateLevels();
		requestLayout();
	}

	public Drawable getIndeterminateDrawable() {
		return indeterminateDrawable;
	}

	public void setIndeterminateDrawable(Drawable indeterminateDrawable) {
		this.indeterminateDrawable = indeterminateDrawable;
	}

	public void setMax(int max) {
		this.max = Math.max(max, 0);
		progress = Math.min(progress, this.max);
		updateLevels();
	}

	public int getMax() {
		return max;
	}

	public void setProgress(int progress) {
		this.progress = Math.max(0, Math.min(progress, max));
		setLevel(R.id.progress, this.progress);
	}

	public void setProgress(int progress, boolean animate) {
		setProgress(progress);
	}

	public int getProgress() {
		return progress;
	}

	public void incrementProgressBy(int diff) {
		setProgress(progress + diff);
	}

	public void setSecondaryProgress(int secondaryProgress) {
		secondary_progress = Math.max(0, Math.min(secondaryProgress, max));
		setLevel(R.id.secondaryProgress, secondary_progress);
	}

	public int getSecondaryProgress() {
		return secondary_progress;
	}

	public void setIndeterminateTintList(ColorStateList tint) {
		if (tint != null)
			spinner.setColor(tint.getDefaultColor());
		invalidate();
	}

	public void setIndeterminateTintMode(PorterDuff.Mode tintMode) {}

	public void setProgressTintList(ColorStateList tint) {
		if (progressDrawable == null)
			return;
		Drawable layer = progressDrawable instanceof LayerDrawable ? ((LayerDrawable)progressDrawable).findDrawableByLayerId(R.id.progress) : null;
		(layer != null ? layer : progressDrawable).mutate().setTintList(tint);
		invalidate();
	}
}
