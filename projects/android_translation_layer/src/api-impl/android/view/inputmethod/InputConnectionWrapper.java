package android.view.inputmethod;

import android.os.Bundle;
import android.view.KeyEvent;

public class InputConnectionWrapper implements InputConnection {

	private InputConnection target;
	private final boolean mutable;

	public InputConnectionWrapper(InputConnection target, boolean mutable) {
		this.target = target;
		this.mutable = mutable;
	}

	public void setTarget(InputConnection target) {
		if (this.target != null && !mutable)
			throw new SecurityException("not mutable");
		this.target = target;
	}

	@Override
	public CharSequence getTextBeforeCursor(int n, int flags) {
		return target.getTextBeforeCursor(n, flags);
	}

	@Override
	public CharSequence getTextAfterCursor(int n, int flags) {
		return target.getTextAfterCursor(n, flags);
	}

	@Override
	public CharSequence getSelectedText(int flags) {
		return target.getSelectedText(flags);
	}

	@Override
	public int getCursorCapsMode(int reqModes) {
		return target.getCursorCapsMode(reqModes);
	}

	@Override
	public ExtractedText getExtractedText(ExtractedTextRequest request, int flags) {
		return target.getExtractedText(request, flags);
	}

	@Override
	public boolean deleteSurroundingText(int beforeLength, int afterLength) {
		return target.deleteSurroundingText(beforeLength, afterLength);
	}

	@Override
	public boolean setComposingText(CharSequence text, int newCursorPosition) {
		return target.setComposingText(text, newCursorPosition);
	}

	@Override
	public boolean setComposingRegion(int start, int end) {
		return target.setComposingRegion(start, end);
	}

	@Override
	public boolean finishComposingText() {
		return target.finishComposingText();
	}

	@Override
	public boolean commitText(CharSequence text, int newCursorPosition) {
		return target.commitText(text, newCursorPosition);
	}

	@Override
	public boolean commitCompletion(CompletionInfo text) {
		return target.commitCompletion(text);
	}

	@Override
	public boolean commitCorrection(CorrectionInfo correctionInfo) {
		return target.commitCorrection(correctionInfo);
	}

	@Override
	public boolean setSelection(int start, int end) {
		return target.setSelection(start, end);
	}

	@Override
	public boolean performEditorAction(int editorAction) {
		return target.performEditorAction(editorAction);
	}

	@Override
	public boolean performContextMenuAction(int id) {
		return target.performContextMenuAction(id);
	}

	@Override
	public boolean beginBatchEdit() {
		return target.beginBatchEdit();
	}

	@Override
	public boolean endBatchEdit() {
		return target.endBatchEdit();
	}

	@Override
	public boolean sendKeyEvent(KeyEvent event) {
		return target.sendKeyEvent(event);
	}

	@Override
	public boolean clearMetaKeyStates(int states) {
		return target.clearMetaKeyStates(states);
	}

	@Override
	public boolean reportFullscreenMode(boolean enabled) {
		return target.reportFullscreenMode(enabled);
	}

	@Override
	public boolean performPrivateCommand(String action, Bundle data) {
		return target.performPrivateCommand(action, data);
	}

	@Override
	public void closeConnection() {
		target.closeConnection();
	}
}
