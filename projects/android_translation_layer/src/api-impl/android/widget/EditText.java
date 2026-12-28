package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.os.Parcel;
import android.os.Parcelable;
import android.text.Editable;
import android.text.Layout;
import android.text.SpannableStringBuilder;
import android.text.TextUtils;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;

/** A text field. What it holds is edited as a whole with the console's keyboard, so the cursor stays at the end. */
public class EditText extends TextView {
	private Drawable cursor;
	private boolean cursor_shows_text_color;

	public EditText(Context context) {
		this(context, null);
	}

	public EditText(Context context, AttributeSet attrs) {
		this(context, attrs, com.android.internal.R.attr.editTextStyle);
	}

	public EditText(Context context, AttributeSet attrs, int defStyle) {
		this(context, attrs, defStyle, 0);
	}

	public EditText(Context context, AttributeSet attrs, int defStyle, int defStyleRes) {
		super(context, attrs, defStyle, defStyleRes);
		TypedArray a = context.obtainStyledAttributes(attrs, com.android.internal.R.styleable.TextView, defStyle, defStyleRes);
		cursor = a.getDrawable(com.android.internal.R.styleable.TextView_textCursorDrawable);
		a.recycle();
		if (cursor == null) {
			cursor = new ColorDrawable(0xffffffff);
			cursor_shows_text_color = true;
		}
		setFocusable(true);
		setFocusableInTouchMode(true);
		setClickable(true);
	}

	@Override
	public Editable getText() {
		CharSequence text = super.getText();
		if (!(text instanceof Editable)) { // the superclass constructor sets the first text
			super.setText(text, BufferType.EDITABLE);
			text = super.getText();
		}
		return (Editable)text;
	}

	@Override
	public Editable getEditableText() {
		return getText();
	}

	@Override
	public void setText(CharSequence text, BufferType type) {
		super.setText(text, BufferType.EDITABLE);
	}

	/* As on Android, a field keeps what was typed when its page goes and comes back. */
	private static class SavedState extends BaseSavedState {
		private final String text;

		SavedState(Parcelable superState, String text) {
			super(superState);
			this.text = text;
		}

		private SavedState(Parcel in) {
			super(in);
			text = in.readString();
		}

		@Override
		public void writeToParcel(Parcel out, int flags) {
			super.writeToParcel(out, flags);
			out.writeString(text);
		}

		public static final Parcelable.Creator<SavedState> CREATOR = new Parcelable.Creator<SavedState>() {
			@Override
			public SavedState createFromParcel(Parcel in) {
				return new SavedState(in);
			}

			@Override
			public SavedState[] newArray(int size) {
				return new SavedState[size];
			}
		};
	}

	@Override
	protected Parcelable onSaveInstanceState() {
		return new SavedState(super.onSaveInstanceState(), getText().toString());
	}

	@Override
	protected void onRestoreInstanceState(Parcelable state) {
		if (!(state instanceof SavedState)) {
			super.onRestoreInstanceState(state);
			return;
		}
		SavedState saved = (SavedState)state;
		super.onRestoreInstanceState(saved.getSuperState());
		setText(saved.text);
	}

	@Override
	public void onDraw(Canvas canvas) {
		super.onDraw(canvas);
		if (!isFocused())
			return;
		if (cursor_shows_text_color)
			cursor.setTint(getCurrentTextColor());
		Layout layout = getLayout();
		int line = layout.getLineCount() - 1;
		int width = getWidth() - getCompoundPaddingLeft() - getCompoundPaddingRight();
		int cursor_width = Math.max(cursor.getIntrinsicWidth(), Math.round(getResources().getDisplayMetrics().density));
		int x = length() == 0 ? 0 : Math.min(Math.round(layout.getLineRight(line)), width - cursor_width);
		int top = getBaseline() - layout.getLineBaseline(0);
		cursor.setBounds(0, 0, cursor_width, layout.getLineBottom(line) - layout.getLineTop(line));
		canvas.save();
		canvas.translate(getCompoundPaddingLeft() + x, top + layout.getLineTop(line));
		cursor.draw(canvas);
		canvas.restore();
	}

	@Override
	protected void onFocusChanged(boolean gainFocus, int direction, android.graphics.Rect previouslyFocusedRect) {
		super.onFocusChanged(gainFocus, direction, previouslyFocusedRect);
		invalidate();
	}

	@Override
	public boolean onKeyUp(int keyCode, KeyEvent event) {
		boolean handled = super.onKeyUp(keyCode, event);
		if ((keyCode == KeyEvent.KEYCODE_DPAD_CENTER || keyCode == KeyEvent.KEYCODE_ENTER) && isEnabled())
			((InputMethodManager)getContext().getSystemService(Context.INPUT_METHOD_SERVICE)).showSoftInput(this, 0);
		return handled;
	}

	@Override
	public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
		outAttrs.imeOptions = getImeOptions();
		outAttrs.hintText = getHint();
		return new BaseInputConnection(this, true) {
			@Override
			public CharSequence getTextBeforeCursor(int length, int flags) {
				return TextUtils.substring(getText(), Math.max(length() - length, 0), length());
			}

			@Override
			public boolean deleteSurroundingText(int before, int after) {
				setText(TextUtils.substring(getText(), 0, Math.max(length() - before, 0)));
				return true;
			}

			@Override
			public boolean commitText(CharSequence text, int newCursorPosition) {
				setText(new SpannableStringBuilder(getText()).append(text));
				return true;
			}

			@Override
			public boolean performEditorAction(int action) {
				onEditorAction(action);
				return true;
			}
		};
	}

	public void selectAll() {}
}
