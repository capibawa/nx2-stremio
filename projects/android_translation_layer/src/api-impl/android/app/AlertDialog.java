package android.app;

import android.R;
import android.content.Context;
import android.content.DialogInterface;
import android.content.res.TypedArray;
import android.graphics.Typeface;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup.LayoutParams;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** Laid out like Material's alert: title, message or list, the caller's view, a row of buttons. */
public class AlertDialog extends Dialog implements DialogInterface {

	private final TextView title;
	private final TextView message;
	private final LinearLayout items;
	private final FrameLayout custom;
	private final LinearLayout bar;
	private final Button[] buttons = new Button[3];

	public AlertDialog(Context context) {
		this(context, 0);
	}

	public AlertDialog(Context context, boolean cancelable, OnCancelListener onCancelListener) {
		this(context);
		setCancelable(cancelable);
		setOnCancelListener(onCancelListener);
	}

	public AlertDialog(Context context, int themeResId) {
		super(context, themeResId != 0 ? themeResId : defaultTheme(context));
		context = getContext();
		int edge = pixels(24);

		LinearLayout panel = new LinearLayout(context);
		panel.setOrientation(LinearLayout.VERTICAL);
		title = new TextView(context, null, R.attr.windowTitleStyle);
		title.setTextSize(20);
		title.setTypeface(title.getTypeface(), Typeface.BOLD);
		title.setPadding(edge, pixels(18), edge, 0);
		title.setVisibility(View.GONE);
		panel.addView(title, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));

		LinearLayout content = new LinearLayout(context);
		content.setOrientation(LinearLayout.VERTICAL);
		message = new TextView(context);
		message.setTextSize(16);
		message.setPadding(edge, pixels(16), edge, 0);
		message.setVisibility(View.GONE);
		content.addView(message, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
		items = new LinearLayout(context);
		items.setOrientation(LinearLayout.VERTICAL);
		content.addView(items, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
		custom = new FrameLayout(context);
		content.addView(custom, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
		ScrollView scroll = new ScrollView(context);
		scroll.addView(content);
		panel.addView(scroll, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, 1));

		bar = new LinearLayout(context);
		bar.setGravity(Gravity.CENTER_VERTICAL | Gravity.RIGHT);
		bar.setPadding(pixels(12), pixels(8), pixels(12), pixels(8));
		bar.setVisibility(View.GONE);
		/* neutral, negative, positive */
		for (int i = 2; i >= 0; i--) {
			buttons[i] = new Button(context, null, R.attr.buttonBarButtonStyle);
			highlightFocus(buttons[i]);
			buttons[i].setVisibility(View.GONE);
			bar.addView(buttons[i], new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
		}
		panel.addView(bar, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
		setContentView(panel);
	}

	/** Android draws this over any focused view whose background shows no focus; here only the buttons of alerts need it */
	private void highlightFocus(Button button) {
		if (button.getBackground() != null && button.getBackground().isStateful())
			return;
		TypedArray a = getContext().obtainStyledAttributes(new int[] {R.attr.selectableItemBackground});
		button.setBackground(a.getDrawable(0));
		a.recycle();
	}

	private static int defaultTheme(Context context) {
		TypedValue theme = new TypedValue();
		context.getTheme().resolveAttribute(R.attr.alertDialogTheme, theme, true);
		return theme.resourceId;
	}

	private int pixels(int dp) {
		return (int)(dp * getContext().getResources().getDisplayMetrics().density);
	}

	@Override
	public void setTitle(CharSequence text) {
		super.setTitle(text);
		title.setText(text);
		title.setVisibility(text != null && text.length() > 0 ? View.VISIBLE : View.GONE);
	}

	public void setMessage(CharSequence text) {
		message.setText(text);
		message.setVisibility(text != null ? View.VISIBLE : View.GONE);
	}

	public void setButton(final int whichButton, CharSequence text, final OnClickListener listener) {
		Button button = getButton(whichButton);
		button.setText(text);
		button.setOnClickListener(new View.OnClickListener() {
			@Override
			public void onClick(View v) {
				if (listener != null)
					listener.onClick(AlertDialog.this, whichButton);
				dismiss();
			}
		});
		button.setVisibility(text == null ? View.GONE : View.VISIBLE);
		boolean any = false;
		for (Button other : buttons)
			any |= other.getVisibility() == View.VISIBLE;
		bar.setVisibility(any ? View.VISIBLE : View.GONE);
	}

	public Button getButton(int whichButton) {
		// BUTTON_POSITIVE = -1, BUTTON_NEGATIVE = -2, BUTTON_NEUTRAL = -3
		return buttons[-1 - whichButton];
	}

	public void setView(View view) {
		custom.removeAllViews();
		if (view != null)
			custom.addView(view);
	}

	private void setItems(CharSequence[] texts, final OnClickListener listener) {
		items.removeAllViews();
		for (int i = 0; i < texts.length; i++) {
			final int which = i;
			Button item = new Button(getContext(), null, R.attr.buttonBarButtonStyle);
			highlightFocus(item);
			item.setAllCaps(false); // that is for the buttons below
			item.setText(texts[i]);
			item.setGravity(Gravity.CENTER_VERTICAL | Gravity.LEFT);
			item.setPadding(pixels(24), pixels(12), pixels(24), pixels(12));
			item.setOnClickListener(new View.OnClickListener() {
				@Override
				public void onClick(View v) {
					if (listener != null)
						listener.onClick(AlertDialog.this, which);
					dismiss();
				}
			});
			items.addView(item, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
		}
	}

	public static class Builder {
		private AlertDialog dialog;

		public Builder(Context context) {
			dialog = new AlertDialog(context);
		}

		public Builder(Context context, int themeResId) {
			dialog = new AlertDialog(context, themeResId);
		}

		public Context getContext() {
			return dialog.getContext();
		}

		public AlertDialog.Builder setPositiveButton(int textId, DialogInterface.OnClickListener listener) {
			return setPositiveButton(dialog.getContext().getText(textId), listener);
		}

		public AlertDialog.Builder setPositiveButton(CharSequence text, DialogInterface.OnClickListener listener) {
			dialog.setButton(DialogInterface.BUTTON_POSITIVE, text, listener);
			return this;
		}

		public AlertDialog.Builder setNegativeButton(CharSequence text, DialogInterface.OnClickListener listener) {
			dialog.setButton(DialogInterface.BUTTON_NEGATIVE, text, listener);
			return this;
		}

		public AlertDialog.Builder setNegativeButton(int textId, DialogInterface.OnClickListener listener) {
			return setNegativeButton(dialog.getContext().getText(textId), listener);
		}

		public AlertDialog.Builder setNeutralButton(CharSequence text, DialogInterface.OnClickListener listener) {
			dialog.setButton(DialogInterface.BUTTON_NEUTRAL, text, listener);
			return this;
		}

		public AlertDialog.Builder setNeutralButton(int textId, DialogInterface.OnClickListener listener) {
			return setNeutralButton(dialog.getContext().getText(textId), listener);
		}

		public AlertDialog.Builder setCancelable(boolean cancelable) {
			dialog.setCancelable(cancelable);
			return this;
		}

		public AlertDialog.Builder setIcon(int iconId) {
			return this;
		}

		public AlertDialog.Builder setTitle(CharSequence title) {
			dialog.setTitle(title);
			return this;
		}

		public AlertDialog.Builder setTitle(int title) {
			return setTitle(dialog.getContext().getText(title));
		}

		public AlertDialog.Builder setMessage(CharSequence message) {
			dialog.setMessage(message);
			return this;
		}

		public AlertDialog.Builder setMessage(int message) {
			return setMessage(dialog.getContext().getText(message));
		}

		public AlertDialog.Builder setView(View view) {
			dialog.setView(view);
			return this;
		}

		public AlertDialog.Builder setItems(CharSequence[] items, final DialogInterface.OnClickListener listener) {
			dialog.setItems(items, listener);
			return this;
		}

		public AlertDialog.Builder setItems(int itemsId, final DialogInterface.OnClickListener listener) {
			return setItems(dialog.getContext().getResources().getTextArray(itemsId), listener);
		}

		public Builder setOnCancelListener(OnCancelListener onCancelListener) {
			dialog.setOnCancelListener(onCancelListener);
			return this;
		}

		public Builder setOnDismissListener(OnDismissListener onDismissListener) {
			dialog.setOnDismissListener(onDismissListener);
			return this;
		}

		public AlertDialog create() {
			return dialog;
		}

		public AlertDialog show() {
			dialog.show();
			return dialog;
		}
	}
}
