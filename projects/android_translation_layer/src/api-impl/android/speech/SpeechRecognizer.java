package android.speech;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;

/** There is no speech recognition here, and apps ask before using it. */
public class SpeechRecognizer {
	private SpeechRecognizer() {}

	public static boolean isRecognitionAvailable(Context context) {
		return false;
	}

	public static SpeechRecognizer createSpeechRecognizer(Context context) {
		return createSpeechRecognizer(context, null);
	}

	public static SpeechRecognizer createSpeechRecognizer(Context context, ComponentName service) {
		throw new UnsupportedOperationException("no speech recognition");
	}

	public void setRecognitionListener(RecognitionListener listener) {}
	public void startListening(Intent intent) {}
	public void stopListening() {}
	public void cancel() {}
	public void destroy() {}
}
