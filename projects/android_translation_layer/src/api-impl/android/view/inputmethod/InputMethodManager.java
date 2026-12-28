package android.view.inputmethod;

import android.os.IBinder;
import android.view.Choreographer;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

/** The input method is the console's own keyboard: it covers the screen, and gives back the whole text. */
public class InputMethodManager {
	private static final int ALL = 1 << 20;

	/* The keyboard opens this many frames after an app asked for it, unless the app takes that back. Stremio's search field
	 * asks again when its text is confirmed, and goes away in the next frame or two. The console's keyboard stops all frames
	 * while it is open: opened at once, it would keep the field there, which asked again after each text. */
	private static final int FRAMES = 10;

	private static View activeView = null;
	private static View wanted;   // who gets the keyboard
	private static int framesLeft;
	private static boolean asking;

	private ArrayList<InputMethodInfo> input_method_list = new ArrayList<InputMethodInfo>();

	public boolean hideSoftInputFromWindow(IBinder windowToken, int flags) {
		activeView = null;
		wanted = null;
		return false;
	}

	public boolean showSoftInput(View view, int flags) {
		if (asking)
			return true;
		activeView = view;
		boolean counting = framesLeft > 0;
		if (wanted == null)
			framesLeft = FRAMES;
		wanted = view;
		if (!counting)
			Choreographer.getInstance().postFrameCallback(countdown);
		return true;
	}

	private static final Choreographer.FrameCallback countdown = new Choreographer.FrameCallback() {
		@Override
		public void doFrame(long frameTimeNanos) {
			if (--framesLeft > 0) {
				Choreographer.getInstance().postFrameCallback(this);
				return;
			}
			View view = wanted;
			wanted = null;
			if (view != null)
				ask(view);
		}
	};

	private static void ask(final View view) {
		final EditorInfo info = new EditorInfo();
		final InputConnection connection = view.onCreateInputConnection(info);
		if (connection == null)
			return;
		final String text = textOf(connection.getTextBeforeCursor(ALL, 0)) + textOf(connection.getTextAfterCursor(ALL, 0));
		asking = true;
		new Thread("keyboard") {
			@Override
			public void run() {
				final String answer = nativeAskText(text);
				view.post(new Runnable() {
					@Override
					public void run() {
						asking = false;
						if (answer != null)
							enter(connection, info, answer);
					}
				});
			}
		}.start();
	}

	private static String textOf(CharSequence text) {
		return text != null ? text.toString() : "";
	}

	private static void enter(InputConnection connection, EditorInfo info, String text) {
		connection.beginBatchEdit();
		connection.deleteSurroundingText(ALL, ALL);
		connection.commitText(text, 1);
		connection.endBatchEdit();
		int action = info.imeOptions & EditorInfo.IME_MASK_ACTION;
		if (action != EditorInfo.IME_ACTION_NONE)
			connection.performEditorAction(action);
	}

	public boolean isFullscreenMode() { return false; }

	public boolean isActive(View view) {
		return activeView == view;
	}

	public List<InputMethodInfo> getEnabledInputMethodList() {
		return input_method_list;
	}

	public List<InputMethodInfo> getInputMethodList() {
		return input_method_list;
	}

	public void restartInput(View view) {}

	public void updateSelection(View view, int selStart, int selEnd, int candidatesStart, int candidatesEnd) {}

	public InputMethodSubtype getCurrentInputMethodSubtype() {
		return new InputMethodSubtype();
	}

	/** Shows the keyboard and waits; null when the text is to stay as it was. */
	private static native String nativeAskText(String text);
}
