package android.app;

import android.R;
import android.atl.annotation.Export;
import android.content.Context;
import android.content.DialogInterface;
import android.content.res.TypedArray;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.util.TypedValue;
import android.view.ContextMenu;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager.LayoutParams;

public class Dialog implements Window.Callback, DialogInterface, KeyEvent.Callback, View.OnCreateContextMenuListener {
	protected long nativePtr;

	protected native long nativeInit(long decor_view);
	private native void nativeSetTitle(long ptr, String title);
	private native void nativeSetContentView(long ptr, long widget);
	private native void nativeShow(long ptr, int gravity, int x, int y, float dim);
	private native void nativeClose(long ptr);
	private native boolean nativeIsShowing(long ptr);

	private Context context;
	private Window window;
	private OnCancelListener onCancelListener;
	private OnDismissListener onDismissListener;
	private OnKeyListener onKeyListener;
	private OnShowListener onShowListener;
	private boolean cancelable = true;
	private boolean canceled_on_touch_outside;
	private boolean showing;

	public Dialog(Context context, int themeResId) {
		if (themeResId == 0) {
			TypedValue theme = new TypedValue();
			context.getTheme().resolveAttribute(R.attr.dialogTheme, theme, true);
			themeResId = theme.resourceId;
		}
		this.context = new ContextThemeWrapper(context, themeResId);
		window = new Window(this.context, this);
		nativePtr = nativeInit(window.getDecorView().widget);
		readTheme();

		window.set_native_window(nativePtr);
	}

	public Dialog(Context context) {
		this(context, 0);
	}

	private void readTheme() {
		Rect screen = new Rect();
		window.getDecorView().getWindowVisibleDisplayFrame(screen);
		TypedArray a = context.obtainStyledAttributes(R.styleable.Window);
		boolean floating = a.getBoolean(R.styleable.Window_windowIsFloating, false);
		if (floating) {
			window.setLayout(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
			int width = screen.width() > screen.height() ? R.styleable.Window_windowMinWidthMajor : R.styleable.Window_windowMinWidthMinor;
			TypedValue value = a.peekValue(width);
			if (value != null && value.type == TypedValue.TYPE_FRACTION)
				window.minimum_width = (int)value.getFraction(screen.width(), screen.width());
			else
				window.minimum_width = Math.min(a.getDimensionPixelSize(width, 0), screen.width());
		}
		if (a.getBoolean(R.styleable.Window_backgroundDimEnabled, floating))
			window.addFlags(LayoutParams.FLAG_DIM_BEHIND);
		window.setDimAmount(a.getFloat(R.styleable.Window_backgroundDimAmount, 0.5f));
		window.setGravity(Gravity.CENTER);
		canceled_on_touch_outside = a.getBoolean(R.styleable.Window_windowCloseOnTouchOutside, false);
		a.recycle();
	}

	public final boolean requestWindowFeature(int featureId) {
		return false;
	}

	public Context getContext() {
		return context;
	}

	public void setContentView(View view) {
		getWindow().setContentView(view);
	}

	public void setContentView(int layoutResId) {
		setContentView(LayoutInflater.from(context).inflate(layoutResId, null));
	}

	public void setContentView(View view, ViewGroup.LayoutParams lp) {
		view.setLayoutParams(lp);
		setContentView(view);
	}

	public void setTitle(CharSequence title) {
		nativeSetTitle(nativePtr, String.valueOf(title));
	}

	public void setTitle(int titleId) {
		nativeSetTitle(nativePtr, context.getString(titleId));
	}

	public void setOwnerActivity(Activity activity) {}

	public void setCancelable(boolean cancelable) {
		this.cancelable = cancelable;
	}

	public void setOnCancelListener(OnCancelListener onCancelListener) {
		this.onCancelListener = onCancelListener;
	}

	public void setOnDismissListener(OnDismissListener onDismissListener) {
		this.onDismissListener = onDismissListener;
	}

	public View findViewById(int id) {
		return window.findViewById(id);
	}

	public void show() {
		System.out.println("showing the Dialog " + this);
		Runnable action = new Runnable() {
			@Override
			public void run() {
				onCreate(null);
				onStart();
				showing = true;
				Rect screen = new Rect();
				window.getDecorView().getWindowVisibleDisplayFrame(screen);
				LayoutParams lp = window.getAttributes();
				window.getDecorView().internalSetDefaultMeasureSpec(widthSpec(lp, screen), measureSpec(lp.height, screen.height()));
				nativeShow(nativePtr, lp.gravity, lp.x, lp.y, (lp.flags & LayoutParams.FLAG_DIM_BEHIND) != 0 ? lp.dimAmount : 0);
				if (onShowListener != null)
					onShowListener.onShow(Dialog.this);
			}
		};
		if (Looper.myLooper() == Looper.getMainLooper()) {
			action.run();
		} else {
			new Handler(Looper.getMainLooper()).post(action);
		}
	}

	/** Like ViewRootImpl: a window as wide as its content gets the narrowest of three widths that the content fits in. */
	private int widthSpec(LayoutParams lp, Rect screen) {
		if (lp.width == LayoutParams.WRAP_CONTENT) {
			View decor = window.getDecorView();
			int preferred = context.getResources().getDimensionPixelSize(com.android.internal.R.dimen.config_prefDialogWidth);
			for (int width : new int[] {preferred, (preferred + screen.width()) / 2}) {
				int spec = View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.AT_MOST);
				decor.measure(spec, measureSpec(lp.height, screen.height()));
				if (width < screen.width() && (decor.getMeasuredWidthAndState() & View.MEASURED_STATE_TOO_SMALL) == 0)
					return spec;
			}
		}
		return measureSpec(lp.width, screen.width());
	}

	private static int measureSpec(int size, int screen) {
		if (size == LayoutParams.WRAP_CONTENT)
			return View.MeasureSpec.makeMeasureSpec(screen, View.MeasureSpec.AT_MOST);
		return View.MeasureSpec.makeMeasureSpec(size >= 0 ? Math.min(size, screen) : screen, View.MeasureSpec.EXACTLY);
	}

	public boolean isShowing() {
		return nativeIsShowing(nativePtr);
	}

	@Export
	public void dismiss() {
		System.out.println("dismissing the Dialog " + Dialog.this);
		if (Looper.myLooper() == Looper.getMainLooper()) {
			dismissDialog();
			return;
		}
		new Handler(Looper.getMainLooper()).post(new Runnable() {
			@Override
			public void run() {
				dismissDialog();
			}
		});
	}

	/**
	 * The window has to be gone when this returns: Compose empties its content next, and one more layout
	 * would fill it again. The listener's call is a message, as in AOSP: NewPipe's RouterActivity
	 * dismisses a dialog before it has kept what the listener ends.
	 */
	private void dismissDialog() {
		// Closing the window asks for another dismissal, which has to do nothing.
		if (!showing)
			return;
		showing = false;
		nativeClose(nativePtr);
		onStop();
		new Handler(Looper.getMainLooper()).post(new Runnable() {
			@Override
			public void run() {
				if (onDismissListener != null)
					onDismissListener.onDismiss(Dialog.this);
			}
		});
	}

	public Window getWindow() {
		return window;
	}

	public void setCanceledOnTouchOutside(boolean cancel) {
		canceled_on_touch_outside = cancel;
	}

	public class Builder {
		public Builder(Context context) {
			System.out.println("making a Dialog$Builder");
		}
	}

	@Override
	public void onContentChanged() {
	}
	@Override
	public boolean onCreatePanelMenu(int featureId, Menu menu) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onCreatePanelMenu'");
	}
	@Override
	public View onCreatePanelView(int featureId) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onCreatePanelView'");
	}
	@Override
	public boolean onPreparePanel(int featureId, View view, Menu menu) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onPreparePanel'");
	}
	@Override
	public boolean onMenuItemSelected(int featureId, MenuItem item) {
		return false;
	}
	@Override
	public void onPanelClosed(int featureId, Menu menu) {}

	@Override
	public boolean onMenuOpened(int featureId, Menu menu) {
		// TODO Auto-generated method stub
		throw new UnsupportedOperationException("Unimplemented method 'onMenuOpened'");
	}

	@Override
	public boolean dispatchKeyEvent(KeyEvent event) {
		if (onKeyListener != null && onKeyListener.onKey(this, event.getKeyCode(), event))
			return true;
		return window.superDispatchKeyEvent(event) || event.dispatch(this, window.getDecorView().getKeyDispatcherState(), this);
	}

	@Override
	public boolean onKeyDown(int keyCode, KeyEvent event) {
		return false; // an unhandled Back comes to onBackPressed from the window
	}

	@Override
	public boolean onKeyUp(int keyCode, KeyEvent event) {
		return false;
	}

	@Override
	public boolean onKeyLongPress(int keyCode, KeyEvent event) {
		return false;
	}

	@Override
	public boolean onKeyMultiple(int keyCode, int repeatCount, KeyEvent event) {
		return false;
	}

	@Override
	public void onCreateContextMenu(ContextMenu menu, View v, ContextMenu.ContextMenuInfo menuInfo) {}

	protected void onCreate(Bundle savedInstanceState) {
		System.out.println("- onCreate - Dialog!");
	}

	protected void onStart() {}

	protected void onStop() {}

	@Export
	private void onTouchOutside() {
		if (cancelable && canceled_on_touch_outside)
			cancel();
	}

	@Export
	public void onBackPressed() {
		if (cancelable)
			cancel();
	}

	public void hide() {
		System.out.println("hiding the Dialog " + this);
		nativeClose(nativePtr);
	}

	@Override
	public void cancel() {
		if (showing && onCancelListener != null)
			onCancelListener.onCancel(this);
		dismiss();
	}

	public void setOnShowListener(OnShowListener onShowListener) {
		this.onShowListener = onShowListener;
	}

	public void setCancelMessage(Message msg) {}

	public void setDismissMessage(Message msg) {}

	public boolean onTouchEvent(MotionEvent event) {
		return false;
	}

	public void setOnKeyListener(OnKeyListener onKeyListener) {
		this.onKeyListener = onKeyListener;
	}

	public View getCurrentFocus() {
		return null;
	}
}
