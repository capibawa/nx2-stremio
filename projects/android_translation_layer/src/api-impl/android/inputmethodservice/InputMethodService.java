package android.inputmethodservice;

import android.app.Dialog;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Region;
import android.os.IBinder;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.CompletionInfo;
import android.view.inputmethod.CorrectionInfo;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.widget.LinearLayout;

public class InputMethodService extends AbstractInputMethodService {
	private LinearLayout kb_box;
	private View kb_view;
	private View candidates_view;
	private Dialog kb_dialog;

	class ATLInputConnection extends BaseInputConnection {
		protected long nativePtr;

		private native long nativeInit();
		private native boolean nativeSetCompositingText(long ptr, String text, int newCursorPosition);
		private native boolean nativeSetCompositingRegion(long ptr, int start, int end);
		private native boolean nativeFinishComposingText(long ptr);
		private native boolean nativeCommitText(long ptr, String text, int newCursorPosition);
		private native boolean nativeDeleteSurroundingText(long ptr, int beforeLength, int afterLength);
		private native boolean nativeSetSelection(long ptr, int start, int end);
		private native boolean nativeSendKeyEvent(long ptr, long time, long key, long state);

		ATLInputConnection() {
			super(null, false);
			nativePtr = nativeInit();
		}

		@Override
		public boolean setComposingText(CharSequence text, int newCursorPosition) {
			return nativeSetCompositingText(nativePtr, text.toString(), newCursorPosition);
		}

		@Override
		public boolean setComposingRegion(int start, int end) {
			return nativeSetCompositingRegion(nativePtr, start, end);
		}

		@Override
		public boolean finishComposingText() {
			return nativeFinishComposingText(nativePtr);
		}

		@Override
		public boolean commitText(CharSequence text, int newCursorPosition) {
			return nativeCommitText(nativePtr, text.toString(), newCursorPosition);
		}

		@Override
		public boolean deleteSurroundingText(int beforeLength, int afterLength) {
			System.out.println("ATLKeyboardIMS: deleteSurroundingText(" + beforeLength + ", " + afterLength + ")");
			return nativeDeleteSurroundingText(nativePtr, beforeLength, afterLength);
		}

		@Override
		public boolean setSelection(int start, int end) {
			return nativeSetSelection(nativePtr, start, end);
		}

		@Override
		public boolean sendKeyEvent(KeyEvent event) {
			System.out.println("softkeyboard preview: sendKeyEvent(" + event + ")");
			return nativeSendKeyEvent(nativePtr, event.getEventTime(), event.getKeyCode(), event.getAction());
		}

		/* these functions are noop on AOSP by default, so we just add a print for debugging purposes and still return false */
		@Override
		public boolean commitCompletion(CompletionInfo completionInfo) {
			System.out.println("softkeyboard preview: commitCompletion(\"" + completionInfo + "\")");
			return false;
		}

		@Override
		public boolean commitCorrection(CorrectionInfo correctionInfo) {
			System.out.println("softkeyboard preview: commitCorrection(\"" + correctionInfo + "\")");
			return false;
		}
	}

	private InputConnection input_connection = new ATLInputConnection();

	public InputMethodService() {}

	public void sendKeyChar(char c) {
		System.out.println("softkeyboard preview: sendKeyChar('" + c + "')");
	}

	public void setInputView(View view) {
		kb_view = view;
	}

	public void setCandidatesView(View view) {
		candidates_view = view;
	}

	public IBinder onBind(Intent intent) {
		return null;
	}

	public LayoutInflater getLayoutInflater() {
		return (LayoutInflater)getSystemService("layout_inflater");
	}

	public boolean onEvaluateInputViewShown() {
		return true;
	}

	public void setCandidatesViewShown(boolean shown) {
	}

	public void showStatusIcon(int resId) {
	}

	public void hideStatusIcon() {
	}

	public void updateInputViewShown() {
	}

	public void updateFullscreenMode() {
	}

	public boolean isFullscreenMode() {
		return false;
	}

	public int getMaxWidth() {
		return (kb_view != null && kb_view.getWidth() > 0) ? kb_view.getWidth() : Resources.getSystem().getDisplayMetrics().widthPixels;
	}

	public EditorInfo getCurrentInputEditorInfo() {
		return new EditorInfo();
	}

	public void requestHideSelf(int flags) {
	}

	public Dialog getWindow() {
		return kb_dialog;
	}

	public InputConnection getCurrentInputConnection() {
		return input_connection;
	}

	/* --- */

	public AbstractInputMethodImpl onCreateInputMethodInterface() {
		return null;
	}

	public View onCreateCandidatesView() {
		return null;
	}

	public View onCreateInputView() {
		return null;
	}

	public void onConfigurationChanged(Configuration configuration) {
	}

	public void onConfigureWindow(Window win, boolean isFullscreen, boolean isCandidatesOnly) {
	}

	public void onComputeInsets(Insets insets) {
	}

	public void onStartInput(EditorInfo info, boolean restarting) {
	}

	public void onFinishInput() {
	}

	public void onStartInputView(EditorInfo info, boolean restarting) {
	}

	public void onBindInput() {
	}

	/* --- */

	public static final class Insets {
		public int contentTopInsets;
		public int visibleTopInsets;
		public final Region touchableRegion = new Region();
		public static final int TOUCHABLE_INSETS_FRAME = ViewTreeObserver.InternalInsetsInfo.TOUCHABLE_INSETS_FRAME;
		public static final int TOUCHABLE_INSETS_CONTENT = ViewTreeObserver.InternalInsetsInfo.TOUCHABLE_INSETS_CONTENT;
		public static final int TOUCHABLE_INSETS_VISIBLE = ViewTreeObserver.InternalInsetsInfo.TOUCHABLE_INSETS_VISIBLE;
		public static final int TOUCHABLE_INSETS_REGION = ViewTreeObserver.InternalInsetsInfo.TOUCHABLE_INSETS_REGION;
		public int touchableInsets;
	}

	public class InputMethodImpl extends AbstractInputMethodImpl {
	}
}
