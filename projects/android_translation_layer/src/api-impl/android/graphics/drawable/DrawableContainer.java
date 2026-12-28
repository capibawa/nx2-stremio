package android.graphics.drawable;

import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Outline;
import android.graphics.PorterDuff;
import android.graphics.Rect;

public class DrawableContainer extends Drawable implements Drawable.Callback {

	private DrawableContainerState state;
	private int curIndex = -1;
	private int alpha = 255;
	private ColorFilter colorFilter;
	private ColorStateList tint;
	private PorterDuff.Mode tintMode;

	public boolean selectDrawable(int idx) {
		if (idx < 0 || idx >= state.childCount || state.drawables[idx] == null)
			idx = -1;
		if (idx == curIndex)
			return false;
		if (curIndex != -1)
			state.drawables[curIndex].setCallback(null);
		curIndex = idx;
		if (idx != -1) {
			Drawable current = state.drawables[idx];
			current.setCallback(this);
			if (alpha != 255)
				current.setAlpha(alpha);
			if (colorFilter != null)
				current.setColorFilter(colorFilter);
			if (tint != null)
				current.setTintList(tint);
			if (tintMode != null)
				current.setTintMode(tintMode);
			current.setState(getState());
			current.setLevel(getLevel());
			current.setBounds(getBounds());
		}
		invalidateSelf();
		return true;
	}

	@Override
	public Drawable getCurrent() {
		return curIndex != -1 ? state.drawables[curIndex] : null;
	}

	@Override
	public void invalidateDrawable(Drawable who) {
		if (who == getCurrent())
			invalidateSelf();
	}

	@Override
	public void scheduleDrawable(Drawable who, Runnable what, long when) {
		if (who == getCurrent())
			scheduleSelf(what, when);
	}

	@Override
	public void unscheduleDrawable(Drawable who, Runnable what) {
		if (who == getCurrent())
			unscheduleSelf(what);
	}

	protected void setConstantState(DrawableContainerState state) {
		this.state = state;
	}

	@Override
	public ConstantState getConstantState() {
		return state;
	}

	public abstract static class DrawableContainerState extends ConstantState {

		private Drawable drawables[] = new Drawable[10];
		private int childCount = 0;
		private DrawableContainer owner;

		public DrawableContainerState(DrawableContainerState orig, DrawableContainer owner, Resources res) {
			this.owner = owner;
			if (orig != null) {
				/* each container has its own children: they hold a state and a place */
				drawables = new Drawable[orig.drawables.length];
				childCount = orig.childCount;
				for (int i = 0; i < childCount; i++) {
					ConstantState child = orig.drawables[i] != null ? orig.drawables[i].getConstantState() : null;
					drawables[i] = child != null ? child.newDrawable(res) : orig.drawables[i];
				}
			}
		}

		public int getCapacity() {
			return drawables.length;
		}

		public int getChildCount() {
			return childCount;
		}

		public Drawable[] getChildren() {
			return drawables;
		}

		public Drawable getChild(int idx) {
			return drawables[idx];
		}

		public int addChild(Drawable dr) {
			if (childCount >= drawables.length) {
				growArray(drawables.length, drawables.length * 2);
			}
			drawables[childCount] = dr;
			return childCount++;
		}

		public void growArray(int oldSize, int newSize) {
			Drawable[] newDrawables = new Drawable[newSize];
			System.arraycopy(drawables, 0, newDrawables, 0, oldSize);
			drawables = newDrawables;
		}

		@Override
		public int getChangingConfigurations() {
			return owner.getChangingConfigurations();
		}
	}

	@Override
	public void draw(Canvas canvas) {
		if (curIndex != -1)
			state.drawables[curIndex].draw(canvas);
	}

	@Override
	public int getIntrinsicHeight() {
		return curIndex != -1 ? state.drawables[curIndex].getIntrinsicHeight() : -1;
	}

	@Override
	public int getIntrinsicWidth() {
		return curIndex != -1 ? state.drawables[curIndex].getIntrinsicWidth() : -1;
	}

	@Override
	protected void onBoundsChange(Rect bounds) {
		if (curIndex != -1)
			state.drawables[curIndex].setBounds(bounds);
	}

	@Override
	protected boolean onStateChange(int[] stateSet) {
		return curIndex != -1 && state.drawables[curIndex].setState(stateSet);
	}

	@Override
	protected boolean onLevelChange(int level) {
		return curIndex != -1 && state.drawables[curIndex].setLevel(level);
	}

	@Override
	public boolean getPadding(Rect padding) {
		return curIndex != -1 ? state.drawables[curIndex].getPadding(padding) : super.getPadding(padding);
	}

	@Override
	public void getOutline(Outline outline) {
		if (curIndex != -1)
			state.drawables[curIndex].getOutline(outline);
	}

	@Override
	public void setAlpha(int alpha) {
		this.alpha = alpha;
		if (curIndex != -1)
			state.drawables[curIndex].setAlpha(alpha);
	}

	@Override
	public int getAlpha() {
		return alpha;
	}

	@Override
	public void setColorFilter(ColorFilter filter) {
		colorFilter = filter;
		if (curIndex != -1)
			state.drawables[curIndex].setColorFilter(filter);
	}

	@Override
	public void setTintList(ColorStateList tint) {
		this.tint = tint;
		if (curIndex != -1)
			state.drawables[curIndex].setTintList(tint);
	}

	@Override
	public void setTintMode(PorterDuff.Mode tintMode) {
		this.tintMode = tintMode;
		if (curIndex != -1)
			state.drawables[curIndex].setTintMode(tintMode);
	}

	public void setEnterFadeDuration(int duration) {}

	public void setExitFadeDuration(int duration) {}
}
