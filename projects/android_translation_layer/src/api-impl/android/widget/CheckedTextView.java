package android.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;

public class CheckedTextView extends TextView implements Checkable {

	private boolean checked;

	public CheckedTextView(Context context) {
		super(context);
	}

	public CheckedTextView(Context context, AttributeSet attributeSet) {
		super(context, attributeSet);
	}

	@Override
	public void setChecked(boolean checked) {
		if (this.checked != checked) {
			this.checked = checked;
			refreshDrawableState();
		}
	}

	@Override
	public boolean isChecked() {
		return checked;
	}

	@Override
	public void toggle() {
		setChecked(!checked);
	}

	@Override
	protected int[] onCreateDrawableState(int extraSpace) {
		int[] state = super.onCreateDrawableState(extraSpace + 1);
		if (checked)
			mergeDrawableStates(state, new int[] {android.R.attr.state_checked});
		return state;
	}

	public void setCheckMarkDrawable(Drawable d) {}

	public Drawable getCheckMarkDrawable() {
		return null;
	}
}
