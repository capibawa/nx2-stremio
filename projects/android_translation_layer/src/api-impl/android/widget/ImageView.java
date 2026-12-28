package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Matrix;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.RectF;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.View;
import com.android.internal.R;

public class ImageView extends View {

	private Drawable drawable = null;
	private int drawable_width = -1;
	private int drawable_height = -1;
	private ScaleType scaleType = ScaleType.FIT_CENTER;
	private Matrix matrix = new Matrix();
	/* how the drawable is placed in the view, null if it fills it */
	private Matrix draw_matrix = null;
	private boolean adjustViewBounds = false;
	private boolean cropToPadding = false;
	private int maxWidth = Integer.MAX_VALUE;
	private int maxHeight = Integer.MAX_VALUE;
	private ColorFilter colorFilter = null;
	private boolean has_color_filter = false;
	private int alpha = 255;
	private ColorStateList tint = null;
	private PorterDuff.Mode tintMode = null;
	private int[] state = null;
	private boolean merge_state = false;

	public ImageView(Context context) {
		this(context, null);
	}

	public ImageView(Context context, AttributeSet attrs) {
		this(context, attrs, 0);
	}

	public ImageView(Context context, AttributeSet attrs, int defStyleAttr) {
		this(context, attrs, defStyleAttr, 0);
	}

	public ImageView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
		super(context, attrs, defStyleAttr, defStyleRes);

		TypedArray a = context.obtainStyledAttributes(attrs, R.styleable.ImageView, defStyleAttr, defStyleRes);
		Drawable src = a.getDrawable(R.styleable.ImageView_src);
		if (src != null)
			setImageDrawable(src);
		cropToPadding = a.getBoolean(R.styleable.ImageView_cropToPadding, false);
		setAdjustViewBounds(a.getBoolean(R.styleable.ImageView_adjustViewBounds, false));
		maxWidth = a.getDimensionPixelSize(R.styleable.ImageView_maxWidth, Integer.MAX_VALUE);
		maxHeight = a.getDimensionPixelSize(R.styleable.ImageView_maxHeight, Integer.MAX_VALUE);
		if (a.hasValue(R.styleable.ImageView_scaleType))
			setScaleType(scaletype_from_int[a.getInt(R.styleable.ImageView_scaleType, 3 /*FIT_CENTER*/)]);
		if (a.hasValue(R.styleable.ImageView_tint)) {
			tint = a.getColorStateList(R.styleable.ImageView_tint);
			applyTint();
		}
		a.recycle();
	}

	public void setImageResource(int resid) {
		setImageDrawable(resid != 0 ? getContext().getDrawable(resid) : null);
	}

	public void setImageBitmap(Bitmap bitmap) {
		setImageDrawable(new BitmapDrawable(getResources(), bitmap));
	}

	public void setImageDrawable(Drawable drawable) {
		if (this.drawable == drawable)
			return;
		if (this.drawable != null) {
			this.drawable.setCallback(null);
			unscheduleDrawable(this.drawable, null);
		}
		int old_width = drawable_width;
		int old_height = drawable_height;
		this.drawable = drawable;
		drawable_width = drawable_height = -1;
		if (drawable != null) {
			drawable.setCallback(this);
			if (drawable.isStateful())
				drawable.setState(getDrawableState());
			drawable.setVisible(getVisibility() == VISIBLE, true);
			drawable_width = drawable.getIntrinsicWidth();
			drawable_height = drawable.getIntrinsicHeight();
			applyTint();
			if (has_color_filter)
				drawable.mutate().setColorFilter(colorFilter);
			if (alpha != 255)
				drawable.mutate().setAlpha(alpha);
		}
		if (old_width != drawable_width || old_height != drawable_height)
			requestLayout();
		invalidate();
	}

	public Drawable getDrawable() {
		return drawable;
	}

	@Override
	public void invalidateDrawable(Drawable drawable) {
		if (drawable == this.drawable) {
			drawable_width = drawable.getIntrinsicWidth();
			drawable_height = drawable.getIntrinsicHeight();
		}
		super.invalidateDrawable(drawable);
	}

	@Override
	protected void drawableStateChanged() {
		super.drawableStateChanged();
		if (drawable != null && drawable.isStateful() && drawable.setState(getDrawableState()))
			invalidateDrawable(drawable);
	}

	@Override
	protected int[] onCreateDrawableState(int extraSpace) {
		if (state == null)
			return super.onCreateDrawableState(extraSpace);
		if (!merge_state)
			return state;
		return mergeDrawableStates(super.onCreateDrawableState(extraSpace + state.length), state);
	}

	public void setImageState(int[] state, boolean merge) {
		this.state = state;
		merge_state = merge;
		if (drawable != null) {
			refreshDrawableState();
			drawable_width = drawable.getIntrinsicWidth();
			drawable_height = drawable.getIntrinsicHeight();
			requestLayout();
		}
	}

	public void setImageLevel(int level) {
		if (drawable != null)
			drawable.setLevel(level);
	}

	/* The next two follow ImageView of the Android Open Source Project, Copyright (C) 2006 */
	@Override
	protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
		int across = paddingLeft + paddingRight;
		int down = paddingTop + paddingBottom;
		int width = drawable != null ? Math.max(drawable_width, 1) : 0;
		int height = drawable != null ? Math.max(drawable_height, 1) : 0;
		boolean resize_width = adjustViewBounds && drawable != null && MeasureSpec.getMode(widthMeasureSpec) != MeasureSpec.EXACTLY;
		boolean resize_height = adjustViewBounds && drawable != null && MeasureSpec.getMode(heightMeasureSpec) != MeasureSpec.EXACTLY;

		if (!resize_width && !resize_height) {
			setMeasuredDimension(resolveSizeAndState(Math.max(width + across, getSuggestedMinimumWidth()), widthMeasureSpec, 0),
			                     resolveSizeAndState(Math.max(height + down, getSuggestedMinimumHeight()), heightMeasureSpec, 0));
			return;
		}

		int adjusted_width = resolveAdjustedSize(width + across, maxWidth, widthMeasureSpec);
		int adjusted_height = resolveAdjustedSize(height + down, maxHeight, heightMeasureSpec);
		float aspect = (float)width / height;
		if (Math.abs((float)(adjusted_width - across) / (adjusted_height - down) - aspect) > 0.0000001) {
			boolean done = false;
			if (resize_width) {
				int fitting = (int)(aspect * (adjusted_height - down)) + across;
				if (!resize_height)
					adjusted_width = resolveAdjustedSize(fitting, maxWidth, widthMeasureSpec);
				if (fitting <= adjusted_width) {
					adjusted_width = fitting;
					done = true;
				}
			}
			if (!done && resize_height) {
				int fitting = (int)((adjusted_width - across) / aspect) + down;
				if (!resize_width)
					adjusted_height = resolveAdjustedSize(fitting, maxHeight, heightMeasureSpec);
				if (fitting <= adjusted_height)
					adjusted_height = fitting;
			}
		}
		setMeasuredDimension(adjusted_width, adjusted_height);
	}

	private static int resolveAdjustedSize(int desired, int max, int spec) {
		switch (MeasureSpec.getMode(spec)) {
			case MeasureSpec.UNSPECIFIED:
				return Math.min(desired, max);
			case MeasureSpec.AT_MOST:
				return Math.min(Math.min(desired, MeasureSpec.getSize(spec)), max);
			default:
				return MeasureSpec.getSize(spec);
		}
	}

	private void placeDrawable() {
		int width = getWidth() - paddingLeft - paddingRight;
		int height = getHeight() - paddingTop - paddingBottom;
		draw_matrix = null;
		if (drawable_width <= 0 || drawable_height <= 0 || scaleType == ScaleType.FIT_XY) {
			drawable.setBounds(0, 0, width, height);
			return;
		}
		drawable.setBounds(0, 0, drawable_width, drawable_height);
		if (scaleType == ScaleType.MATRIX) {
			if (!matrix.isIdentity())
				draw_matrix = matrix;
			return;
		}
		if (width == drawable_width && height == drawable_height)
			return;
		draw_matrix = new Matrix();
		float scale_x = (float)width / drawable_width;
		float scale_y = (float)height / drawable_height;
		switch (scaleType) {
			case CENTER:
				center(1, width, height);
				break;
			case CENTER_CROP:
				center(Math.max(scale_x, scale_y), width, height);
				break;
			case CENTER_INSIDE:
				center(Math.min(1, Math.min(scale_x, scale_y)), width, height);
				break;
			default:
				Matrix.ScaleToFit fit = scaleType == ScaleType.FIT_START ? Matrix.ScaleToFit.START
				                      : scaleType == ScaleType.FIT_END   ? Matrix.ScaleToFit.END
				                                                         : Matrix.ScaleToFit.CENTER;
				draw_matrix.setRectToRect(new RectF(0, 0, drawable_width, drawable_height), new RectF(0, 0, width, height), fit);
				break;
		}
	}

	private void center(float scale, int width, int height) {
		draw_matrix.setScale(scale, scale);
		draw_matrix.postTranslate(Math.round((width - drawable_width * scale) / 2), Math.round((height - drawable_height * scale) / 2));
	}

	@Override
	public void onDraw(Canvas canvas) {
		if (drawable == null || drawable_width == 0 || drawable_height == 0)
			return;
		placeDrawable();
		canvas.save();
		if (cropToPadding)
			canvas.clipRect(paddingLeft, paddingTop, getWidth() - paddingRight, getHeight() - paddingBottom);
		else if (scaleType == ScaleType.CENTER_CROP || scaleType == ScaleType.CENTER || scaleType == ScaleType.MATRIX)
			canvas.clipRect(0, 0, getWidth(), getHeight());
		canvas.translate(paddingLeft, paddingTop);
		if (draw_matrix != null)
			canvas.concat(draw_matrix);
		drawable.draw(canvas);
		canvas.restore();
	}

	public void setAdjustViewBounds(boolean adjustViewBounds) {
		this.adjustViewBounds = adjustViewBounds;
		if (adjustViewBounds)
			setScaleType(ScaleType.FIT_CENTER);
	}

	public boolean getAdjustViewBounds() {
		return adjustViewBounds;
	}

	public void setMaxWidth(int width) {
		maxWidth = width;
		requestLayout();
	}

	public int getMaxWidth() {
		return maxWidth;
	}

	public void setMaxHeight(int height) {
		maxHeight = height;
		requestLayout();
	}

	public int getMaxHeight() {
		return maxHeight;
	}

	public void setCropToPadding(boolean crop) {
		cropToPadding = crop;
		invalidate();
	}

	public boolean getCropToPadding() {
		return cropToPadding;
	}

	public void setScaleType(ScaleType scaleType) {
		if (scaleType == null)
			throw new NullPointerException();
		if (this.scaleType != scaleType) {
			this.scaleType = scaleType;
			requestLayout();
			invalidate();
		}
	}

	public ScaleType getScaleType() {
		return scaleType;
	}

	public void setImageMatrix(Matrix matrix) {
		this.matrix = new Matrix(matrix);
		invalidate();
	}

	public Matrix getImageMatrix() {
		if (drawable != null)
			placeDrawable();
		return draw_matrix != null ? new Matrix(draw_matrix) : Matrix.IDENTITY_MATRIX;
	}

	/**
	 * Options for scaling the bounds of an image to the bounds of this view.
	 */
	public enum ScaleType {
		/**
		 * Scale using the image matrix when drawing. The image matrix can be set using
		 * {@link ImageView#setImageMatrix(Matrix)}. From XML, use this syntax:
		 * <code>android:scaleType="matrix"</code>.
		 */
		MATRIX(0),
		/**
		 * Scale the image using {@link Matrix.ScaleToFit#FILL}.
		 * From XML, use this syntax: <code>android:scaleType="fitXY"</code>.
		 */
		FIT_XY(1),
		/**
		 * Scale the image using {@link Matrix.ScaleToFit#START}.
		 * From XML, use this syntax: <code>android:scaleType="fitStart"</code>.
		 */
		FIT_START(2),
		/**
		 * Scale the image using {@link Matrix.ScaleToFit#CENTER}.
		 * From XML, use this syntax:
		 * <code>android:scaleType="fitCenter"</code>.
		 */
		FIT_CENTER(3),
		/**
		 * Scale the image using {@link Matrix.ScaleToFit#END}.
		 * From XML, use this syntax: <code>android:scaleType="fitEnd"</code>.
		 */
		FIT_END(4),
		/**
		 * Center the image in the view, but perform no scaling.
		 * From XML, use this syntax: <code>android:scaleType="center"</code>.
		 */
		CENTER(5),
		/**
		 * Scale the image uniformly (maintain the image's aspect ratio) so
		 * that both dimensions (width and height) of the image will be equal
		 * to or larger than the corresponding dimension of the view
		 * (minus padding). The image is then centered in the view.
		 * From XML, use this syntax: <code>android:scaleType="centerCrop"</code>.
		 */
		CENTER_CROP(6),
		/**
		 * Scale the image uniformly (maintain the image's aspect ratio) so
		 * that both dimensions (width and height) of the image will be equal
		 * to or less than the corresponding dimension of the view
		 * (minus padding). The image is then centered in the view.
		 * From XML, use this syntax: <code>android:scaleType="centerInside"</code>.
		 */
		CENTER_INSIDE(7);

		ScaleType(int ni) {
			nativeInt = ni;
		}
		final int nativeInt;
	}
	private static final ScaleType[] scaletype_from_int = {
		ScaleType.MATRIX,
		ScaleType.FIT_XY,
		ScaleType.FIT_START,
		ScaleType.FIT_CENTER,
		ScaleType.FIT_END,
		ScaleType.CENTER,
		ScaleType.CENTER_CROP,
		ScaleType.CENTER_INSIDE,
	};

	public final void setColorFilter(int color, PorterDuff.Mode mode) {
		setColorFilter(new PorterDuffColorFilter(color, mode));
	}

	public void setColorFilter(int color) {
		setColorFilter(color, PorterDuff.Mode.SRC_ATOP);
	}

	public void setColorFilter(ColorFilter filter) {
		if (colorFilter == filter)
			return;
		colorFilter = filter;
		has_color_filter = true;
		if (drawable != null)
			drawable.mutate().setColorFilter(filter);
		invalidate();
	}

	public ColorFilter getColorFilter() {
		return colorFilter;
	}

	public void clearColorFilter() {
		setColorFilter(null);
	}

	public void setImageAlpha(int alpha) {
		this.alpha = alpha & 0xff;
		if (drawable != null)
			drawable.mutate().setAlpha(this.alpha);
		invalidate();
	}

	public int getImageAlpha() {
		return alpha;
	}

	public void setImageTintList(ColorStateList tint) {
		this.tint = tint;
		applyTint();
	}

	public ColorStateList getImageTintList() {
		return tint;
	}

	public void setImageTintMode(PorterDuff.Mode tintMode) {
		this.tintMode = tintMode;
		applyTint();
	}

	public PorterDuff.Mode getImageTintMode() {
		return tintMode;
	}

	private void applyTint() {
		if (drawable == null || tint == null && tintMode == null)
			return;
		drawable.mutate();
		if (tint != null)
			drawable.setTintList(tint);
		if (tintMode != null)
			drawable.setTintMode(tintMode);
		if (drawable.isStateful())
			drawable.setState(getDrawableState());
		invalidate();
	}
}
