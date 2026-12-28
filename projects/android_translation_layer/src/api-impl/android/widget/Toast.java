package android.widget;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.util.Slog;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;
import java.util.List;

/** A short message over the activity in front. They come one after the other, as on Android. */
public class Toast {
	public static final int LENGTH_SHORT = 0;
	public static final int LENGTH_LONG = 1;

	private static final String TAG = "Toast";
	private static final Handler handler = new Handler(Looper.getMainLooper());
	/** the first is the one that shows; main thread only */
	private static final List<Toast> toasts = new ArrayList<Toast>();

	private final Context mContext;
	private View view;
	private int duration;
	private int gravity = Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL;
	private int xOffset;
	private int yOffset;

	public Toast(Context context) {
		mContext = context;
		yOffset = pixels(48);
	}

	public static Toast makeText(Context context, int resId, int duration) {
		return makeText(context, context.getText(resId), duration);
	}

	public static Toast makeText(Context context, CharSequence text, int duration) {
		Toast toast = new Toast(context);
		GradientDrawable frame = new GradientDrawable();
		frame.setColor(0xF0323232);
		frame.setCornerRadius(toast.pixels(22));
		TextView message = new TextView(context);
		message.setText(text);
		message.setTextSize(14);
		message.setTextColor(Color.WHITE);
		message.setMaxWidth(toast.pixels(480));
		message.setPadding(toast.pixels(24), toast.pixels(12), toast.pixels(24), toast.pixels(12));
		message.setBackground(frame);
		toast.view = message;
		toast.duration = duration;
		return toast;
	}

	private int pixels(int dp) {
		return (int)(dp * mContext.getResources().getDisplayMetrics().density);
	}

	public void show() {
		if (view == null)
			throw new RuntimeException("setView must have been called");
		if (view instanceof TextView)
			Slog.i(TAG, "message: " + ((TextView)view).getText());
		handler.post(new Runnable() {
			@Override
			public void run() {
				if (toasts.contains(Toast.this))
					return;
				toasts.add(Toast.this);
				if (toasts.size() == 1)
					showFirst();
			}
		});
	}

	public void cancel() {
		handler.post(new Runnable() {
			@Override
			public void run() {
				remove();
			}
		});
	}

	private static void showFirst() {
		final Toast toast = toasts.get(0);
		Activity activity = Activity.internalGetInFront();
		if (activity != null) {
			FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, toast.gravity);
			params.setMargins(toast.xOffset, toast.yOffset, toast.xOffset, toast.yOffset);
			((ViewGroup)activity.getWindow().getDecorView()).addView(toast.view, params);
		}
		handler.postDelayed(new Runnable() {
			@Override
			public void run() {
				toast.remove();
			}
		}, toast.duration == LENGTH_LONG ? 3500 : 2000);
	}

	private void remove() {
		int at = toasts.indexOf(this);
		if (at < 0)
			return;
		toasts.remove(at);
		if (view.getParent() != null)
			((ViewGroup)view.getParent()).removeView(view);
		if (at == 0 && !toasts.isEmpty())
			showFirst();
	}

	public void setView(View view) {
		this.view = view;
	}

	public View getView() {
		return view;
	}

	public void setText(CharSequence text) {
		((TextView)view).setText(text);
	}

	public void setText(int resId) {
		setText(mContext.getText(resId));
	}

	public void setDuration(int duration) {
		this.duration = duration;
	}

	public int getDuration() {
		return duration;
	}

	public void setGravity(int gravity, int xOffset, int yOffset) {
		this.gravity = gravity;
		this.xOffset = xOffset;
		this.yOffset = yOffset;
	}
}
