package android.text.style;

import android.content.Context;
import android.graphics.drawable.Drawable;

public class ImageSpan extends DynamicDrawableSpan {
	private final Drawable drawable;

	public ImageSpan(Context context, int resId) {
		this(context, resId, ALIGN_BOTTOM);
	}

	public ImageSpan(Context context, int resId, int verticalAlignment) {
		super(verticalAlignment);
		drawable = context.getDrawable(resId);
		drawable.setBounds(0, 0, drawable.getIntrinsicWidth(), drawable.getIntrinsicHeight());
	}

	public ImageSpan(Drawable d) {
		this(d, ALIGN_BOTTOM);
	}

	public ImageSpan(Drawable d, String source) {
		this(d, ALIGN_BOTTOM);
	}

	public ImageSpan(Drawable d, int verticalAlignment) {
		super(verticalAlignment);
		drawable = d;
	}

	public Drawable getDrawable() {
		return drawable;
	}
}
