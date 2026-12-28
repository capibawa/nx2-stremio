package com.android.internal.view.menu;

import android.app.Dialog;
import android.content.ComponentName;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.view.ContextMenu;
import android.view.Gravity;
import android.view.MenuItem;
import android.view.SubMenu;
import android.view.View;
import android.view.View.MeasureSpec;
import android.view.Window;
import android.view.WindowManager.LayoutParams;
import android.widget.LinearLayout;
import android.widget.TextView;
import com.android.internal.R;
import java.util.ArrayList;
import java.util.List;

/** The menu of a view that was pressed for long: a small window at the place that was pressed. */
public class ContextMenuBuilder implements ContextMenu {
	private final Context context;
	private final List<Item> items = new ArrayList<Item>();

	public ContextMenuBuilder(Context context) {
		this.context = context;
	}

	/** @return whether the view has a menu */
	public boolean showPopup(View view, float x, float y, final Window.Callback callback) {
		view.createContextMenu(this);
		if (!hasVisibleItems())
			return false;
		final Dialog popup = new Dialog(context);
		LinearLayout rows = new LinearLayout(context);
		rows.setOrientation(LinearLayout.VERTICAL);
		for (final Item item : items) {
			if (!item.visible)
				continue;
			View row = createRow(item);
			row.setOnClickListener(new View.OnClickListener() {
				@Override
				public void onClick(View v) {
					if (item.listener == null || !item.listener.onMenuItemClick(item))
						callback.onMenuItemSelected(Window.FEATURE_CONTEXT_MENU, item);
					popup.dismiss();
				}
			});
			rows.addView(row);
		}
		popup.setOnDismissListener(new DialogInterface.OnDismissListener() {
			@Override
			public void onDismiss(DialogInterface dialog) {
				callback.onPanelClosed(Window.FEATURE_CONTEXT_MENU, ContextMenuBuilder.this);
			}
		});
		popup.setCanceledOnTouchOutside(true);

		Window window = popup.getWindow();
		TypedArray a = context.obtainStyledAttributes(null, R.styleable.PopupWindow, R.attr.contextPopupMenuStyle, 0);
		window.setBackgroundDrawable(a.getDrawable(R.styleable.PopupWindow_popupBackground));
		window.getDecorView().setElevation(a.getDimension(R.styleable.PopupWindow_popupElevation, 0));
		a.recycle();
		window.clearFlags(LayoutParams.FLAG_DIM_BEHIND);
		window.minimum_width = 0;
		window.setContentView(rows);

		/* moved as far as it takes to be on the screen */
		Rect screen = new Rect();
		view.getWindowVisibleDisplayFrame(screen);
		int[] location = new int[2];
		view.getLocationOnScreen(location);
		rows.measure(MeasureSpec.UNSPECIFIED, MeasureSpec.UNSPECIFIED);
		LayoutParams params = window.getAttributes();
		if (view.isLayoutRtl())
			x -= rows.getMeasuredWidth();
		params.gravity = Gravity.TOP | Gravity.LEFT;
		params.x = Math.max(0, Math.min(location[0] + Math.round(x), screen.right - rows.getMeasuredWidth()));
		params.y = Math.max(0, Math.min(location[1] + Math.round(y), screen.bottom - rows.getMeasuredHeight()));
		popup.show();
		return true;
	}

	/** Like Android's popup_menu_item_layout.xml. */
	private View createRow(Item item) {
		float density = context.getResources().getDisplayMetrics().density;
		TypedArray a = context.obtainStyledAttributes(new int[] {R.attr.textAppearanceLargePopupMenu});
		TypedArray b = context.obtainStyledAttributes(new int[] {R.attr.listChoiceBackgroundIndicator});
		TextView row = new TextView(context);
		row.setTextAppearance(context, a.getResourceId(0, 0));
		row.setBackground(b.getDrawable(0));
		a.recycle();
		b.recycle();
		row.setText(item.title);
		row.setSingleLine(true);
		row.setGravity(Gravity.CENTER_VERTICAL);
		row.setPadding((int)(16 * density), 0, (int)(16 * density), 0);
		row.setMinWidth((int)(196 * density));
		row.setFocusable(true);
		row.setEnabled(item.enabled);
		row.setLayoutParams(new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (int)(48 * density)));
		return row;
	}

	@Override
	public MenuItem add(int groupId, int itemId, int order, CharSequence title) {
		Item item = new Item(groupId, itemId, order, title);
		int at = items.size();
		while (at > 0 && items.get(at - 1).order > order)
			at--;
		items.add(at, item);
		return item;
	}

	@Override
	public MenuItem add(int groupId, int itemId, int order, int titleRes) {
		return add(groupId, itemId, order, context.getText(titleRes));
	}

	@Override
	public MenuItem add(CharSequence title) {
		return add(0, 0, 0, title);
	}

	@Override
	public MenuItem add(int titleRes) {
		return add(0, 0, 0, titleRes);
	}

	@Override
	public MenuItem findItem(int id) {
		for (Item item : items) {
			if (item.id == id)
				return item;
		}
		return null;
	}

	@Override
	public MenuItem getItem(int index) {
		return items.get(index);
	}

	@Override
	public int size() {
		return items.size();
	}

	@Override
	public boolean hasVisibleItems() {
		for (Item item : items) {
			if (item.visible)
				return true;
		}
		return false;
	}

	@Override
	public void clear() {
		items.clear();
	}

	@Override
	public void removeItem(int id) {
		items.remove(findItem(id));
	}

	@Override
	public void removeGroup(int groupId) {
		for (int i = items.size() - 1; i >= 0; i--) {
			if (items.get(i).group == groupId)
				items.remove(i);
		}
	}

	@Override
	public void setGroupVisible(int groupId, boolean visible) {
		for (Item item : items) {
			if (item.group == groupId)
				item.visible = visible;
		}
	}

	@Override
	public void close() {}

	/* only the items are shown */

	@Override
	public void clearHeader() {}

	@Override
	public ContextMenu setHeaderTitle(CharSequence title) {
		return this;
	}

	@Override
	public ContextMenu setHeaderTitle(int titleRes) {
		return this;
	}

	@Override
	public ContextMenu setHeaderIcon(int iconRes) {
		return this;
	}

	@Override
	public ContextMenu setHeaderIcon(Drawable icon) {
		return this;
	}

	@Override
	public ContextMenu setHeaderView(View view) {
		throw new UnsupportedOperationException("a context menu's own header view");
	}

	@Override
	public void setGroupCheckable(int groupId, boolean checkable, boolean exclusive) {
		throw new UnsupportedOperationException("check marks in a context menu");
	}

	@Override
	public SubMenu addSubMenu(int titleRes) {
		return addSubMenu(0, 0, 0, titleRes);
	}

	@Override
	public SubMenu addSubMenu(int groupId, int itemId, int order, int titleRes) {
		return addSubMenu(groupId, itemId, order, context.getText(titleRes));
	}

	@Override
	public SubMenu addSubMenu(int groupId, int itemId, int order, CharSequence title) {
		throw new UnsupportedOperationException("a menu within a context menu");
	}

	@Override
	public int addIntentOptions(int groupId, int itemId, int order, ComponentName caller, Intent[] specifics, Intent intent, int flags, MenuItem[] outSpecificItems) {
		return 0; // no other apps
	}

	private static class Item implements MenuItem {
		private final int group;
		private final int id;
		private final int order;
		private CharSequence title;
		private CharSequence titleCondensed;
		private Drawable icon;
		private OnMenuItemClickListener listener;
		private boolean visible = true;
		private boolean enabled = true;
		private boolean checkable;
		private boolean checked;

		private Item(int group, int id, int order, CharSequence title) {
			this.group = group;
			this.id = id;
			this.order = order;
			this.title = title;
		}

		@Override
		public int getItemId() {
			return id;
		}

		@Override
		public int getGroupId() {
			return group;
		}

		@Override
		public int getOrder() {
			return order;
		}

		@Override
		public CharSequence getTitle() {
			return title;
		}

		@Override
		public MenuItem setTitle(CharSequence title) {
			this.title = title;
			return this;
		}

		@Override
		public MenuItem setTitle(int titleRes) {
			throw new UnsupportedOperationException("a context menu item's title by its number");
		}

		@Override
		public CharSequence getTitleCondensed() {
			return titleCondensed != null ? titleCondensed : title;
		}

		@Override
		public MenuItem setTitleCondensed(CharSequence title) {
			titleCondensed = title;
			return this;
		}

		@Override
		public Drawable getIcon() {
			return icon;
		}

		@Override
		public MenuItem setIcon(Drawable icon) {
			this.icon = icon;
			return this;
		}

		@Override
		public MenuItem setIcon(int iconRes) {
			return this; // not shown
		}

		@Override
		public MenuItem setIconTintList(ColorStateList tint) {
			return this;
		}

		@Override
		public boolean isVisible() {
			return visible;
		}

		@Override
		public MenuItem setVisible(boolean visible) {
			this.visible = visible;
			return this;
		}

		@Override
		public boolean isEnabled() {
			return enabled;
		}

		@Override
		public MenuItem setEnabled(boolean enabled) {
			this.enabled = enabled;
			return this;
		}

		@Override
		public boolean isCheckable() {
			return checkable;
		}

		@Override
		public MenuItem setCheckable(boolean checkable) {
			this.checkable = checkable;
			return this;
		}

		@Override
		public boolean isChecked() {
			return checked;
		}

		@Override
		public MenuItem setChecked(boolean checked) {
			this.checked = checked;
			return this;
		}

		@Override
		public MenuItem setOnMenuItemClickListener(OnMenuItemClickListener listener) {
			this.listener = listener;
			return this;
		}

		@Override
		public MenuItem setIntent(Intent intent) {
			throw new UnsupportedOperationException("a context menu item that starts an activity");
		}

		@Override
		public MenuItem setAlphabeticShortcut(char key) {
			return this;
		}

		@Override
		public MenuItem setNumericShortcut(char key) {
			return this;
		}

		@Override
		public MenuItem setShortcut(char numeric, char alphabetic) {
			return this;
		}

		@Override
		public boolean hasSubMenu() {
			return false;
		}

		@Override
		public SubMenu getSubMenu() {
			return null;
		}

		/* views in the place of an item are for an action bar */

		@Override
		public View getActionView() {
			return null;
		}

		@Override
		public MenuItem setActionView(View view) {
			return this;
		}

		@Override
		public MenuItem setActionView(int layoutRes) {
			return this;
		}

		@Override
		public void setShowAsAction(int action) {}

		@Override
		public MenuItem setShowAsActionFlags(int action) {
			return this;
		}

		@Override
		public MenuItem setOnActionExpandListener(OnActionExpandListener listener) {
			return this;
		}

		@Override
		public boolean expandActionView() {
			return false;
		}

		@Override
		public boolean isActionViewExpanded() {
			return false;
		}
	}
}
