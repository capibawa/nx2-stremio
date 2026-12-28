package android.view;

import android.R;
import android.animation.LayoutTransition;
import android.annotation.UnsupportedAppUsage;
import android.atl.GskCanvas;
import android.atl.annotation.Export;
import android.content.Context;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.Parcelable;
import android.util.AttributeSet;
import android.util.Log;
import android.util.Slog;
import android.util.SparseArray;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.Iterator;
import java.util.Objects;

public class ViewGroup extends View implements ViewParent, ViewManager {
	/* clang-format off */
	static final int FLAG_CLIP_CHILDREN        = (1 << 0);
	static final int FLAG_INVALIDATE_REQUIRED  = (1 << 2);
	static final int FLAG_ANIMATION_DONE       = (1 << 4);
	static final int FLAG_OPTIMIZE_INVALIDATE  = (1 << 7);
	static final int FLAG_CLEAR_TRANSFORMATION = (1 << 8);
	@UnsupportedAppUsage
	protected static final int FLAG_USE_CHILD_DRAWING_ORDER = (1 << 10);
	@UnsupportedAppUsage
	protected static final int FLAG_SUPPORT_STATIC_TRANSFORMATIONS = (1 << 11);
	private static final int FLAG_MASK_FOCUSABILITY  = (3 << 17);
	public static final int FOCUS_BEFORE_DESCENDANTS = (1 << 17);
	public static final int FOCUS_AFTER_DESCENDANTS  = (2 << 17);
	public static final int FOCUS_BLOCK_DESCENDANTS  = (3 << 17);
	@UnsupportedAppUsage
	protected static final int FLAG_DISALLOW_INTERCEPT = (1 << 19);
	static final int FLAG_IS_TRANSITION_GROUP          = (1 << 24);
	static final int FLAG_IS_TRANSITION_GROUP_SET      = (1 << 25);
	static final int FLAG_TOUCHSCREEN_BLOCKS_FOCUS     = (1 << 26);
	/* clang-format on */

	public ArrayList<View> children;
	private ArrayList<View> detachedChildren;
	private boolean pendingHideDetachedChildren = false;
	private OnHierarchyChangeListener onHierarchyChangeListener;
	private LayoutTransition transition;
	private ViewGroupOverlay viewGroupOverlay;

	public ViewGroup(Context context) {
		this(context, null);
	}

	public ViewGroup(Context context, AttributeSet attrs) {
		this(context, attrs, 0);
	}

	public ViewGroup(Context context, AttributeSet attrs, int defStyleAttr) {
		this(context, attrs, defStyleAttr, 0);
	}

	public ViewGroup(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
		super(context, attrs, defStyleAttr);

		children = new ArrayList<View>();
		detachedChildren = new ArrayList<View>();
		TypedArray a = context.obtainStyledAttributes(attrs, com.android.internal.R.styleable.ViewGroup, defStyleAttr, defStyleRes);
		if (a.hasValue(com.android.internal.R.styleable.ViewGroup_descendantFocusability))
			setDescendantFocusability((a.getInt(com.android.internal.R.styleable.ViewGroup_descendantFocusability, 0) + 1) << 17);
		setClipChildren(a.getBoolean(com.android.internal.R.styleable.ViewGroup_clipChildren, true));
		a.recycle();
	}

	public void addView(View child) {
		addView(child, -1);
	}

	public void addView(View child, int index) {
		LayoutParams params = child.getLayoutParams();
		if (params == null) {
			params = generateDefaultLayoutParams();
		}
		addView(child, index, params);
	}

	public void addView(View child, LayoutParams params) {
		addView(child, -1, params);
	}

	public void addView(View child, int width, int height) {
		final LayoutParams params = generateDefaultLayoutParams();
		params.width = width;
		params.height = height;
		addView(child, params);
	}

	public void addView(View child, int index, LayoutParams params) {
		addViewInternal(child, index, params, true);
		requestLayout();
	}

	@Override
	boolean resolveLayoutDirection() {
		if (!super.resolveLayoutDirection())
			return false;
		for (int i = 0; i < children.size(); i++)
			children.get(i).resolveLayoutDirection();
		return true;
	}

	public void onViewAdded(View view) {}
	public void onViewRemoved(View view) {}

	protected void addViewInternal(View child, int index, LayoutParams params, boolean callOnViewAdded) {
		if (child.parent == this)
			return;
		if (!checkLayoutParams(params))
			params = generateLayoutParams(params);

		child.parent = this;
		child.setLayoutParams(params);
		child.resolveLayoutDirection();
		if (index < 0)
			index = children.size();
		children.add(index, child);
		int sortedIndex = index;
		for (View v : children) {
			if (v.getZ() != 0.0f) {
				// sort children by z-order
				ArrayList<View> sortedChildren = new ArrayList<View>(children);
				sortedChildren.sort(new Comparator<View>() {
					@Override
					public int compare(View o1, View o2) {
						return Float.compare(o1.getZ(), o2.getZ());
					}
				});
				sortedIndex = sortedChildren.indexOf(child);
				break;
			}
		}
		native_addView(widget, child.widget, sortedIndex, params);
		if (child.hasFocus())
			requestChildFocus(child, child.findFocus());
		if (callOnViewAdded) {
			onViewAdded(child);
			if (onHierarchyChangeListener != null)
				onHierarchyChangeListener.onChildViewAdded(this, child);
		}
	}

	private View touchTarget;
	private boolean intercepting_touch = false;

	private boolean isTouchPointInView(float x, float y, View child) {
		if (child.getVisibility() != View.VISIBLE)
			return false;
		float localX = x + getScrollX() - child.getLeft() - child.getTranslationX();
		float localY = y + getScrollY() - child.getTop() - child.getTranslationY();
		return localX >= 0 && localX <= child.getWidth() && localY >= 0 && localY <= child.getHeight();
	}

	private boolean dispatchTransformedTouchEvent(MotionEvent event, boolean cancel, View child) {
		int oldAction = event.getAction();
		if (cancel)
			event.setAction(MotionEvent.ACTION_CANCEL);

		float offsetX = getScrollX() - child.getLeft() - child.getTranslationX();
		float offsetY = getScrollY() - child.getTop() - child.getTranslationY();
		event.offsetLocation(offsetX, offsetY);
		boolean handled = child.dispatchTouchEvent(event);
		event.offsetLocation(-offsetX, -offsetY);

		if (cancel)
			event.setAction(oldAction);
		return handled;
	}

	@Export
	@Override
	public boolean dispatchTouchEvent(MotionEvent event) {
		int action = event.getActionMasked();
		if (action == MotionEvent.ACTION_DOWN) {
			if (touchTarget != null) {
				dispatchTransformedTouchEvent(event, true, touchTarget);
				touchTarget = null;
			}
			disallowIntercept = false;
			intercepting_touch = false;
		}

		if (!intercepting_touch && !disallowIntercept && (action == MotionEvent.ACTION_DOWN || touchTarget != null)) {
			intercepting_touch = onInterceptTouchEvent(event);
			if ((intercepting_touch) && touchTarget != null) {
				dispatchTransformedTouchEvent(event, true, touchTarget);
				touchTarget = null;
			}
		}

		boolean handled = false;

		if (!intercepting_touch && touchTarget != null) {
			handled = dispatchTransformedTouchEvent(event, false, touchTarget);
		} else if (!intercepting_touch && action == MotionEvent.ACTION_DOWN) {
			// Find a child that handles the gesture, trying siblings front to back.
			for (int i = children.size() - 1; i >= 0; i--) {
				View child = children.get(i);
				if (!isTouchPointInView(event.getX(), event.getY(), child))
					continue;
				handled = dispatchTransformedTouchEvent(event, false, child);
				if (handled) {
					touchTarget = child;
					break;
				}
			}
		}

		if (touchTarget == null)
			handled = super.dispatchTouchEvent(event);

		if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
			touchTarget = null;
			intercepting_touch = false;
			disallowIntercept = false;
		}

		return handled;
	}

	protected boolean addViewInLayout(View child, int index, LayoutParams params) {
		if (detachedChildren.contains(child))
			attachViewToParent(child, index, params);
		else
			addViewInternal(child, index, params, true);
		return true;
	}

	protected boolean addViewInLayout(View child, int index, LayoutParams params, boolean preventRequestLayout) {
		if (detachedChildren.contains(child))
			attachViewToParent(child, index, params);
		else
			addViewInternal(child, index, params, true);
		if (!preventRequestLayout)
			requestLayout();
		return true;
	}

	// This internal method is used to share code between removeView and removeViewInLayout.
	// Reusing removeView in removeViewInLayout is not possible, because e.g.
	// ViewPager overrides removeView to call removeViewInLayout
	protected void removeViewInternal(View child) {
		if (child == null || child.parent != this)
			return;
		boolean hadFocus = unFocusChild(child);
		child.parent = null;
		children.remove(child);
		native_removeView(widget, child.widget);
		if (hadFocus)
			onFocusedChildRemoved(child);
		onViewRemoved(child);
		if (onHierarchyChangeListener != null) {
			onHierarchyChangeListener.onChildViewRemoved(this, child);
		}
	}

	public void removeView(View child) {
		removeViewInternal(child);
		requestLayout();
	}

	public void removeViewInLayout(View child) {
		removeViewInternal(child);
	}

	public void removeViewAt(int index) {
		removeView(children.get(index));
	}

	public void removeAllViews() {
		View focused = focusedChild;
		if (focused != null)
			unFocusChild(focused);
		for (Iterator<View> it = children.iterator(); it.hasNext();) {
			View child = it.next();
			child.parent = null;
			it.remove();
			native_removeView(widget, child.widget);
			onViewRemoved(child);
			if (onHierarchyChangeListener != null) {
				onHierarchyChangeListener.onChildViewRemoved(this, child);
			}
		}
		if (focused != null)
			onFocusedChildRemoved(focused);
		requestLayout();
	}

	public void detachViewFromParent(int index) {
		detachViewFromParent(getChildAt(index));
	}

	public void attachViewToParent(View view, int index, LayoutParams params) {
		if (!detachedChildren.remove(view)) {
			addViewInternal(view, index, params, false);
		}
		if (!checkLayoutParams(params))
			params = generateLayoutParams(params);

		view.parent = this;
		view.setLayoutParams(params);
		view.resolveLayoutDirection();
		if (index < 0)
			index = children.size();
		children.add(index, view);
		view.native_setVisibility(view.widget, view.getVisibility(), view.getAlpha(), view.isEnabled());
		if (view.hasFocus())
			requestChildFocus(view, view.findFocus());
	}

	protected void removeDetachedView(View child, boolean animate) {
		if (!detachedChildren.remove(child))
			return;
		boolean hadFocus = unFocusChild(child);
		child.parent = null;
		native_removeView(widget, child.widget);
		if (hadFocus)
			onFocusedChildRemoved(child);
		if (onHierarchyChangeListener != null) {
			onHierarchyChangeListener.onChildViewRemoved(this, child);
		}
	}

	@Override
	protected void dispatchVisibilityChanged(View changedView, int visibility) {
		if (children == null) // happens if this gets called during super constructor
			return;

		for (View child : children) {
			child.dispatchVisibilityChanged(changedView, visibility);
		}
	}

	protected native void native_addView(long widget, long child, int index, LayoutParams params);
	protected native void native_removeView(long widget, long child);
	@Override
	protected native void native_drawChildren(long widget, long snapshot);
	protected native void native_drawChild(long widget, long child, long snapshot);
	@Override
	protected void native_drawContent(long widget, long snapshot) {}

	public View getChildAt(int index) {
		try {
			return children.get(index);
		} catch (IndexOutOfBoundsException e) {
			return null;
		}
	}

	public int indexOfChild(View child) {
		return children.indexOf(child);
	}

	public void updateViewLayout(View view, ViewGroup.LayoutParams params) {
		view.setLayoutParams(params);
		view.requestLayout();
	}

	public LayoutParams generateLayoutParams(AttributeSet attrs) {
		return new LayoutParams(getContext(), attrs);
	}
	protected LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) {
		return p;
	}

	public void bringChildToFront(View child) {
		// TODO: actually implement this (might make sense to implement it in the subclasses instead), when applicable
	}

	@Override
	protected void dispatchSaveInstanceState(SparseArray<Parcelable> container) {
		super.dispatchSaveInstanceState(container);
		for (int i = 0; i < getChildCount(); i++) {
			View child = getChildAt(i);
			if (child.isSaveFromParentEnabled())
				child.dispatchSaveInstanceState(container);
		}
	}

	protected void dispatchFreezeSelfOnly(SparseArray<Parcelable> container) {
		super.dispatchSaveInstanceState(container);
	}

	@Override
	protected void dispatchRestoreInstanceState(SparseArray<Parcelable> container) {
		super.dispatchRestoreInstanceState(container);
		for (int i = 0; i < getChildCount(); i++) {
			View child = getChildAt(i);
			if (child.isSaveFromParentEnabled())
				child.dispatchRestoreInstanceState(container);
		}
	}

	protected void dispatchThawSelfOnly(SparseArray<Parcelable> container) {
		super.dispatchRestoreInstanceState(container);
	}

	/**
	 * Returns the number of children in the group.
	 *
	 * @return a positive integer representing the number of children in
	 *         the group
	 */
	public int getChildCount() {
		// called from View's constructor, before there is a list, by a subclass's requestLayout()
		return children == null ? 0 : children.size();
	}

	public void setMotionEventSplittingEnabled(boolean enabled) {}

	public void setOnHierarchyChangeListener(OnHierarchyChangeListener listener) {
		this.onHierarchyChangeListener = listener;
	}

	protected boolean checkLayoutParams(LayoutParams params) {
		return true;
	}

	public LayoutTransition getLayoutTransition() {
		if (transition == null)
			transition = new LayoutTransition();
		return transition;
	}

	public static int getChildMeasureSpec(int spec, int padding, int childDimension) {
		int specMode = MeasureSpec.getMode(spec);
		int specSize = MeasureSpec.getSize(spec);
		int size = Math.max(0, specSize - padding);
		int resultSize = 0;
		int resultMode = 0;
		switch (specMode) {
			// Parent has imposed an exact size on us
			case MeasureSpec.EXACTLY:
				if (childDimension >= 0) {
					resultSize = childDimension;
					resultMode = MeasureSpec.EXACTLY;
				} else if (childDimension == LayoutParams.MATCH_PARENT) {
					// Child wants to be our size. So be it.
					resultSize = size;
					resultMode = MeasureSpec.EXACTLY;
				} else if (childDimension == LayoutParams.WRAP_CONTENT) {
					// Child wants to determine its own size. It can't be
					// bigger than us.
					resultSize = size;
					resultMode = MeasureSpec.AT_MOST;
				}
				break;
			// Parent has imposed a maximum size on us
			case MeasureSpec.AT_MOST:
				if (childDimension >= 0) {
					// Child wants a specific size... so be it
					resultSize = childDimension;
					resultMode = MeasureSpec.EXACTLY;
				} else if (childDimension == LayoutParams.MATCH_PARENT) {
					// Child wants to be our size, but our size is not fixed.
					// Constrain child to not be bigger than us.
					resultSize = size;
					resultMode = MeasureSpec.AT_MOST;
				} else if (childDimension == LayoutParams.WRAP_CONTENT) {
					// Child wants to determine its own size. It can't be
					// bigger than us.
					resultSize = size;
					resultMode = MeasureSpec.AT_MOST;
				}
				break;
			// Parent asked to see how big we want to be
			case MeasureSpec.UNSPECIFIED:
				if (childDimension >= 0) {
					// Child wants a specific size... let them have it
					resultSize = childDimension;
					resultMode = MeasureSpec.EXACTLY;
				} else if (childDimension == LayoutParams.MATCH_PARENT) {
					// Child wants to be our size... find out how big it should
					// be
					resultSize = 0; // View.sUseZeroUnspecifiedMeasureSpec ? 0 : size;
					resultMode = MeasureSpec.UNSPECIFIED;
				} else if (childDimension == LayoutParams.WRAP_CONTENT) {
					// Child wants to determine its own size.... find out how
					// big it should be
					resultSize = 0; // View.sUseZeroUnspecifiedMeasureSpec ? 0 : size;
					resultMode = MeasureSpec.UNSPECIFIED;
				}
				break;
		}
		// noinspection ResourceType
		return MeasureSpec.makeMeasureSpec(resultSize, resultMode);
	}

	protected void measureChildWithMargins(View child,
	                                       int parentWidthMeasureSpec, int widthUsed,
	                                       int parentHeightMeasureSpec, int heightUsed) {
		final MarginLayoutParams lp = (MarginLayoutParams)child.getLayoutParams();
		final int childWidthMeasureSpec = getChildMeasureSpec(parentWidthMeasureSpec, paddingLeft + paddingRight + lp.leftMargin + lp.rightMargin + widthUsed, lp.width);
		final int childHeightMeasureSpec = getChildMeasureSpec(parentHeightMeasureSpec, paddingTop + paddingBottom + lp.topMargin + lp.bottomMargin + heightUsed, lp.height);
		child.measure(childWidthMeasureSpec, childHeightMeasureSpec);
	}

	protected void measureChild(View child, int parentWidthMeasureSpec,
	                            int parentHeightMeasureSpec) {
		final LayoutParams lp = child.getLayoutParams();
		final int childWidthMeasureSpec = getChildMeasureSpec(parentWidthMeasureSpec, paddingLeft + paddingRight, lp.width);
		final int childHeightMeasureSpec = getChildMeasureSpec(parentHeightMeasureSpec, paddingTop + paddingBottom, lp.height);
		child.measure(childWidthMeasureSpec, childHeightMeasureSpec);
	}

	protected void measureChildren(int widthMeasureSpec, int heightMeasureSpec) {
		for (View child : children) {
			measureChild(child, widthMeasureSpec, heightMeasureSpec);
		}
	}

	public void setAddStatesFromChildren(boolean addsStates) {}

	public void startViewTransition(View view) {}
	public void endViewTransition(View view) {}

	protected LayoutParams generateDefaultLayoutParams() {
		return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
	}

	private boolean children_drawing_order_enabled;

	protected void setChildrenDrawingOrderEnabled(boolean enabled) {
		children_drawing_order_enabled = enabled;
		native_setChildOrder(widget, enabled);
	}
	private native void native_setChildOrder(long widget, boolean custom);

	/** Lists draw the selected child last, over its neighbors. */
	@Export
	private long[] childWidgetsInDrawingOrder() {
		long[] widgets = new long[children.size()];
		for (int i = 0; i < widgets.length; i++)
			widgets[i] = children.get(getChildDrawingOrder(widgets.length, i)).widget;
		return widgets;
	}

	public void requestDisallowInterceptTouchEvent(boolean disallowIntercept) {
		for (ViewGroup iter = this; iter != null; iter = iter.parent instanceof ViewGroup ? (ViewGroup)iter.parent : null)
			iter.disallowIntercept = disallowIntercept;
	}

	protected boolean isChildrenDrawingOrderEnabled() {
		return children_drawing_order_enabled;
	}

	@Override
	public boolean onStartNestedScroll(View child, View target, int nestedScrollAxes) {
		return false;
	}

	@Override
	public boolean onNestedPreFling(View target, float velocityX, float velocityY) {
		return false;
	}

	@Override
	public boolean onNestedFling(View target, float velocityX, float velocityY, boolean consumed) {
		return false;
	}

	public void setClipToPadding(boolean clipToPadding) {}

	public View findViewById(int id) {
		if (Log.isLoggable(TAG, Log.VERBOSE))
			Slog.v(TAG, "findViewById: looking for id: " + String.format("%x", id) + "(" + getResources().getAssets().getResourceName(id) + ")"
			            + " | checking: " + this + ",id: " + String.format("%x", this.getId()) + ", id_str: " + this.getIdName());
		if (this.id == id) {
			if (Log.isLoggable(TAG, Log.VERBOSE))
				Slog.v(TAG, "findViewById: found: " + this + " | id: " + String.format("%x", this.getId()) + ", id_str: " + this.getIdName());
			return this;
		}
		for (View child : children) {
			View result = child.findViewById(id);
			if (result != null)
				return result;
		}
		return null;
	}

	public void detachViewFromParent(View view) {
		children.remove(view);
		view.parent = null;
		detachedChildren.add(view);
		if (!pendingHideDetachedChildren) {
			pendingHideDetachedChildren = true;
			post(new Runnable() {
				@Override
				public void run() {
					pendingHideDetachedChildren = false;
					for (View child : detachedChildren)
						child.native_setVisibility(child.widget, GONE, 0, false);
				}
			});
		}
	}

	public void setTouchscreenBlocksFocus(boolean touchscreenBlocksFocus) {}

	private boolean clip_children = true;

	public void setClipChildren(boolean clipChildren) {
		if (clip_children != clipChildren) {
			clip_children = clipChildren;
			native_setClipChildren(widget, clipChildren);
		}
	}
	private native void native_setClipChildren(long widget, boolean clip);

	@Override
	/* Copyright (C) 2006 The Android Open Source Project */
	protected void drawableStateChanged() {
		super.drawableStateChanged();

		if (children == null)
			return;
		for (View child : children) {
			if (child.isDuplicateParentStateEnabled()) {
				child.refreshDrawableState();
			}
		}
	}

	@Override
	/* Copyright (C) 2006 The Android Open Source Project */
	public void dispatchSetSelected(boolean selected) {
		if (children == null)
			return;
		for (View child : children)
			child.setSelected(selected);
	}

	@Override
	/* Copyright (C) 2006 The Android Open Source Project */
	public void dispatchSetActivated(boolean activated) {
		if (children == null)
			return;
		for (View child : children)
			child.setActivated(activated);
	}

	@Override
	/* Copyright (C) 2006 The Android Open Source Project */
	protected void dispatchSetPressed(boolean pressed) {
		if (children == null)
			return;
		for (View child : children) {
			// Children that are clickable on their own should not
			// show a pressed state when their parent view does.
			// Clearing a pressed state always propagates.
			if (!pressed || (!child.isClickable() && !child.isLongClickable())) {
				child.setPressed(pressed);
			}
		}
	}

	@Override
	public View findViewWithTag(Object tag) {
		if (Objects.equals(tag, getTag()))
			return this;
		for (View child : children) {
			View result = child.findViewWithTag(tag);
			if (result != null)
				return result;
		}
		return null;
	}

	public void setLayoutTransition(LayoutTransition transition) {
		this.transition = transition;
	}

	public boolean drawChild(Canvas canvas, View child, long drawingTime) {
		if (canvas instanceof GskCanvas)
			native_drawChild(widget, child.widget, ((GskCanvas)canvas).snapshot);
		return false;
	}

	protected void cleanupLayoutState(View child) {}

	public boolean shouldDelayChildPressedState() { return false; }

	public void removeAllViewsInLayout() {
		for (int i = getChildCount() - 1; i >= 0; i--) {
			removeViewInLayout(getChildAt(i));
		}
	}

	public void offsetChildrenTopAndBottom(int offset) {
		// FIXME
	}

	/* sign 1: from the descendant's coordinates to this view's, -1: the other way */
	private void offsetRect(View descendant, Rect rect, int sign) {
		for (View v = descendant; v != this; v = (View)v.parent) {
			if (!(v.parent instanceof View))
				throw new IllegalArgumentException("parameter must be a descendant of this view");
			rect.offset(sign * (v.getLeft() - v.getScrollX()), sign * (v.getTop() - v.getScrollY()));
		}
	}

	public final void offsetDescendantRectToMyCoords(View descendant, Rect rect) {
		offsetRect(descendant, rect, 1);
	}

	public final void offsetRectIntoDescendantCoords(View descendant, Rect rect) {
		offsetRect(descendant, rect, -1);
	}

	public boolean getClipToPadding() { return false; }

	public static class LayoutParams {
		public static final int FILL_PARENT = -1;
		public static final int MATCH_PARENT = -1;
		public static final int WRAP_CONTENT = -2;

		public int width = 0;
		public int height = 0;

		public LayoutParams() {
			// FIXME
		}

		public LayoutParams(int width, int height) {
			this.width = width;
			this.height = height;
		}

		public LayoutParams(Context context, AttributeSet attrs) {
			TypedArray a = context.obtainStyledAttributes(attrs, R.styleable.ViewGroup_Layout);
			setBaseAttributes(a, R.styleable.ViewGroup_Layout_layout_width, R.styleable.ViewGroup_Layout_layout_height);
			a.recycle();
		}

		protected void setBaseAttributes(TypedArray a, int widthAttr, int heightAttr) {
			width = a.getLayoutDimension(widthAttr, "layout_width");
			height = a.getLayoutDimension(heightAttr, "layout_height");
		}

		public void resolveLayoutDirection(int layoutDirection) {}

		/**
		 * Used to animate layouts.
		 */
		//public LayoutAnimationController.AnimationParameters layoutAnimationParameters;
	}

	public static class MarginLayoutParams extends ViewGroup.LayoutParams {
		public int leftMargin;
		public int topMargin;
		public int rightMargin;
		public int bottomMargin;
		private int layoutDirection = View.LAYOUT_DIRECTION_LTR;
		/** given as start and end */
		private boolean relative;

		public MarginLayoutParams() {
			super();
		}

		public MarginLayoutParams(LayoutParams params) {
			super();
			width = params.width;
			height = params.height;
		}

		public MarginLayoutParams(int width, int height) {
			super(width, height);
		}

		public MarginLayoutParams(Context context, AttributeSet attributeSet) {
			super(context, attributeSet);
			TypedArray a = context.obtainStyledAttributes(attributeSet, com.android.internal.R.styleable.ViewGroup_MarginLayout);

			int margin = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_margin, -1);

			int marginVertical = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginVertical, -1);
			int marginHorizontal = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginHorizontal, -1);

			int marginStart = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginStart, Integer.MIN_VALUE);
			int marginEnd = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginEnd, Integer.MIN_VALUE);

			leftMargin = 0;
			topMargin = 0;
			rightMargin = 0;
			bottomMargin = 0;

			if (margin >= 0) {
				leftMargin = margin;
				topMargin = margin;
				rightMargin = margin;
				bottomMargin = margin;
			} else {
				if (marginVertical >= 0) {
					topMargin = marginVertical;
					bottomMargin = marginVertical;
				} else {
					topMargin = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginTop, 0);
					bottomMargin = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginBottom, 0);
				}

				if (marginHorizontal >= 0) {
					leftMargin = marginHorizontal;
					rightMargin = marginHorizontal;
				} else {
					leftMargin = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginLeft, 0);
					rightMargin = a.getDimensionPixelSize(com.android.internal.R.styleable.ViewGroup_MarginLayout_layout_marginRight, 0);

					if (marginStart != Integer.MIN_VALUE)
						setMarginStart(marginStart);
					if (marginEnd != Integer.MIN_VALUE)
						setMarginEnd(marginEnd);
				}
			}

			a.recycle();
		}

		public MarginLayoutParams(ViewGroup.MarginLayoutParams source) {
			super();
			width = source.width;
			height = source.height;
			leftMargin = source.leftMargin;
			topMargin = source.topMargin;
			rightMargin = source.rightMargin;
			bottomMargin = source.bottomMargin;
			layoutDirection = source.layoutDirection;
			relative = source.relative;
		}

		public void setMargins(int left, int top, int right, int bottom) {
			leftMargin = left;
			topMargin = top;
			rightMargin = right;
			bottomMargin = bottom;
			relative = false;
		}

		public int getMarginStart() {
			return layoutDirection == View.LAYOUT_DIRECTION_RTL ? rightMargin : leftMargin;
		}

		public int getMarginEnd() {
			return layoutDirection == View.LAYOUT_DIRECTION_RTL ? leftMargin : rightMargin;
		}

		public void setMarginStart(int marginStart) {
			if (layoutDirection == View.LAYOUT_DIRECTION_RTL)
				rightMargin = marginStart;
			else
				leftMargin = marginStart;
			relative = true;
		}

		public void setMarginEnd(int marginEnd) {
			if (layoutDirection == View.LAYOUT_DIRECTION_RTL)
				leftMargin = marginEnd;
			else
				rightMargin = marginEnd;
			relative = true;
		}

		public int getLayoutDirection() {
			return layoutDirection;
		}

		public void setLayoutDirection(int layoutDirection) {
			resolveLayoutDirection(layoutDirection);
		}

		public boolean isMarginRelative() {
			return relative;
		}

		@Override
		public void resolveLayoutDirection(int layoutDirection) {
			if (layoutDirection == this.layoutDirection)
				return;
			this.layoutDirection = layoutDirection;
			if (relative) {
				int start = leftMargin;
				leftMargin = rightMargin;
				rightMargin = start;
			}
		}
	}

	public interface OnHierarchyChangeListener {
		public void onChildViewAdded(View parent, View child);
		public void onChildViewRemoved(View parent, View child);
	}

	@Override
	public void onNestedScrollAccepted(View child, View target, int nestedScrollAxes) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onNestedScrollAccepted'");
	}

	@Override
	public void onNestedPreScroll(View target, int dx, int dy, int[] consumed) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onNestedPreScroll'");
	}

	@Override
	public void onNestedScroll(View target, int dxConsumed, int dyConsumed, int dxUnconsumed, int dyUnconsumed) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onNestedScroll'");
	}

	@Override
	public void onStopNestedScroll(View target) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onStopNestedScroll'");
	}

	private int descendantFocusability = FOCUS_BEFORE_DESCENDANTS;
	private View focusedChild; // the child that is or contains the focused view

	public int getDescendantFocusability() {
		return descendantFocusability;
	}

	public void setDescendantFocusability(int focusability) {
		descendantFocusability = focusability;
	}

	public View getFocusedChild() {
		return focusedChild;
	}

	@Override
	public boolean hasFocus() {
		return isFocused() || focusedChild != null;
	}

	@Override
	public View findFocus() {
		if (isFocused())
			return this;
		return focusedChild != null ? focusedChild.findFocus() : null;
	}

	@Override
	public boolean hasFocusable() {
		if (getVisibility() != VISIBLE)
			return false;
		if (super.hasFocusable())
			return true;
		if (descendantFocusability != FOCUS_BLOCK_DESCENDANTS)
			for (View child : children)
				if (child.hasFocusable())
					return true;
		return false;
	}

	@Override
	public void requestChildFocus(View child, View focused) {
		if (descendantFocusability == FOCUS_BLOCK_DESCENDANTS)
			return;
		super.unFocus();
		if (focusedChild != child) {
			if (focusedChild != null)
				focusedChild.unFocus();
			focusedChild = child;
		}
		if (parent != null)
			parent.requestChildFocus(this, focused);
	}

	@Override
	public void clearChildFocus(View child) {
		focusedChild = null;
		if (parent != null)
			parent.clearChildFocus(this);
	}

	@Override
	public void clearFocus() {
		if (focusedChild == null) {
			super.clearFocus();
		} else {
			View child = focusedChild;
			focusedChild = null;
			child.clearFocus();
		}
	}

	@Override
	void unFocus() {
		if (focusedChild == null) {
			super.unFocus();
		} else {
			focusedChild.unFocus();
			focusedChild = null;
		}
	}

	/* the view in here that has the focus must let go of it, or it still thinks later that it has it */
	@Override
	void gainFocus(int direction, Rect previouslyFocusedRect) {
		if (focusedChild != null) {
			focusedChild.unFocus();
			focusedChild = null;
		}
		super.gainFocus(direction, previouslyFocusedRect);
	}

	/** A group that scrolls overrides this. */
	@Override
	public boolean requestChildRectangleOnScreen(View child, Rect rectangle, boolean immediate) {
		return false;
	}

	@Override
	public void focusableViewAvailable(View v) {
		if (descendantFocusability == FOCUS_BLOCK_DESCENDANTS || getVisibility() != VISIBLE || (isFocused() && descendantFocusability != FOCUS_AFTER_DESCENDANTS))
			return;
		if (!isWindowRoot) {
			if (parent != null)
				parent.focusableViewAvailable(v);
			return;
		}
		if (!windowShown)
			return;
		View focus = findFocus();
		/* a group that prefers to give the focus to its children does so once there's one */
		boolean fromGroup = focus instanceof ViewGroup && ((ViewGroup)focus).descendantFocusability == FOCUS_AFTER_DESCENDANTS;
		if (fromGroup) {
			ViewParent p = v.getParent();
			while (p != null && p != focus)
				p = p.getParent();
			fromGroup = p == focus;
		}
		if (focus == null || fromGroup)
			v.requestFocus();
	}

	@Override
	public boolean requestFocus(int direction, Rect previouslyFocusedRect) {
		switch (descendantFocusability) {
			case FOCUS_BLOCK_DESCENDANTS:
				return super.requestFocus(direction, previouslyFocusedRect);
			case FOCUS_BEFORE_DESCENDANTS:
				return super.requestFocus(direction, previouslyFocusedRect) || onRequestFocusInDescendants(direction, previouslyFocusedRect);
			case FOCUS_AFTER_DESCENDANTS:
				return onRequestFocusInDescendants(direction, previouslyFocusedRect) || super.requestFocus(direction, previouslyFocusedRect);
			default:
				throw new IllegalStateException("descendant focusability must be one of FOCUS_BEFORE_DESCENDANTS, FOCUS_AFTER_DESCENDANTS, FOCUS_BLOCK_DESCENDANTS but is " + descendantFocusability);
		}
	}

	protected boolean onRequestFocusInDescendants(int direction, Rect previouslyFocusedRect) {
		boolean forward = (direction & FOCUS_FORWARD) != 0;
		int count = children.size();
		for (int i = 0; i < count; i++) {
			View child = children.get(forward ? i : count - 1 - i);
			if (child.getVisibility() == VISIBLE && child.requestFocus(direction, previouslyFocusedRect))
				return true;
		}
		return false;
	}

	@Override
	public void addFocusables(ArrayList<View> views, int direction, int focusableMode) {
		int count = views.size();
		if (descendantFocusability != FOCUS_AFTER_DESCENDANTS)
			super.addFocusables(views, direction, focusableMode);
		if (descendantFocusability == FOCUS_BLOCK_DESCENDANTS)
			return;
		for (View child : new ArrayList<View>(children))
			if (child.getVisibility() == VISIBLE)
				child.addFocusables(views, direction, focusableMode);
		if (descendantFocusability == FOCUS_AFTER_DESCENDANTS && views.size() == count)
			super.addFocusables(views, direction, focusableMode);
	}

	@Override
	public View focusSearch(View focused, int direction) {
		if (isWindowRoot)
			return FocusFinder.getInstance().findNextFocus(this, focused, direction);
		return parent != null ? parent.focusSearch(focused, direction) : null;
	}

	@Override
	public boolean showContextMenuForChild(View originalView, float x, float y) {
		return getParent() != null && getParent().showContextMenuForChild(originalView, x, y);
	}

	@Override
	public boolean dispatchKeyEvent(KeyEvent event) {
		if (isFocused())
			return super.dispatchKeyEvent(event);
		return focusedChild != null && focusedChild.dispatchKeyEvent(event);
	}

	@Override
	public boolean dispatchUnhandledMove(View focused, int direction) {
		return focusedChild != null && focusedChild.dispatchUnhandledMove(focused, direction);
	}

	/* before a child is removed; the result is for onFocusedChildRemoved() */
	private boolean unFocusChild(View child) {
		if (child != focusedChild)
			return false;
		child.unFocus();
		return true;
	}

	private void onFocusedChildRemoved(View child) {
		clearChildFocus(child);
		refocus(child);
	}

	public boolean getClipChildren() {
		return clip_children;
	}

	@Override
	public void onDescendantInvalidated(View child, View target) {}

	public boolean getTouchscreenBlocksFocus() { return false; }

	public ViewGroupOverlay getOverlay() {
		if (viewGroupOverlay == null)
			viewGroupOverlay = new ViewGroupOverlay();
		return viewGroupOverlay;
	}

	public void scheduleLayoutAnimation() {}

	public boolean addStatesFromChildren() { return false; }

	private boolean transitionGroup;

	public void setTransitionGroup(boolean isTransitionGroup) {
		transitionGroup = isTransitionGroup;
	}

	public boolean isTransitionGroup() {
		return transitionGroup;
	}

	protected int getChildDrawingOrder(int childCount, int drawingPosition) {
		return drawingPosition;
	}
}
