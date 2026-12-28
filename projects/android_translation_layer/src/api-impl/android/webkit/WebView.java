package android.webkit;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.ViewGroup;
import java.util.Arrays;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * There is no browser here (WebKit is larger than the rest of the app): a page is shown as a QR code, to be opened on
 * a phone.
 */
public class WebView extends ViewGroup {

	private static final int QUIET = 4; // light squares around the code

	/** what the YouTube player of an app asks its page for */
	private static final Pattern VIDEO = Pattern.compile("(?:load|cue)Video\\('([\\w-]+)'");

	private byte[] code; // see native_code()
	private String[] text; // two lines below the code
	private Object youTubeBridge;

	public WebView(Context context) {
		this(context, null);
	}

	public WebView(Context context, AttributeSet attrs) {
		this(context, attrs, 0);
	}

	public WebView(Context context, AttributeSet attrs, int defStyleAttr) {
		super(context, attrs, defStyleAttr);
		setWillNotDraw(false);
	}

	@Override
	public void onDraw(Canvas canvas) {
		if (code == null)
			return;
		int side = (int)Math.sqrt(code.length);
		float line = getHeight() / 20f;
		int square = Math.max(1, (int)(Math.min(getWidth(), getHeight() - 4 * line) / (side + 2 * QUIET)));
		int size = square * (side + 2 * QUIET);
		int left = (getWidth() - size) / 2;
		int top = (int)((getHeight() - 4 * line - size) / 2);
		Paint paint = new Paint();

		canvas.drawColor(Color.BLACK);
		paint.setColor(Color.WHITE);
		canvas.drawRect(left, top, left + size, top + size, paint);
		paint.setColor(Color.BLACK);
		for (int i = 0; i < code.length; i++) {
			int x = left + (QUIET + i % side) * square, y = top + (QUIET + i / side) * square;
			if (code[i] != 0)
				canvas.drawRect(x, y, x + square, y + square, paint);
		}
		paint.setColor(Color.WHITE);
		paint.setAntiAlias(true);
		paint.setTextSize(line * 0.8f);
		paint.setTextAlign(Paint.Align.CENTER);
		canvas.drawText(text[0], getWidth() / 2f, top + size + 1.5f * line, paint);
		canvas.drawText(text[1], getWidth() / 2f, top + size + 2.7f * line, paint);
	}

	public WebSettings getSettings() {
		return new WebSettings();
	}

	public void setDownloadListener(DownloadListener downloadListener) {}

	public void setScrollBarStyle(int scrollBarStyle) {}

	public void setWebViewClient(WebViewClient webViewClient) {}

	public boolean canGoBack() {
		return false;
	}

	public void goBack() {}

	public void setVerticalScrollBarEnabled(boolean enabled) {}
	public void setVerticalScrollbarOverlay(boolean overlay) {}
	public void setInitialScale(int scaleInPercent) {}

	public void addJavascriptInterface(Object object, String name) {
		if ("YouTubePlayerBridge".equals(name)) // of the library androidyoutubeplayer
			youTubeBridge = object;
	}

	public void setWebChromeClient(WebChromeClient dummy) {}

	public void removeAllViews() {}

	public void destroy() {}

	public void loadUrl(String url) {
		if (!url.startsWith("javascript:")) {
			show(url, "Scan this code to open the page on your phone.", "What you install there shows up here after a restart.");
			return;
		}
		Matcher video = VIDEO.matcher(url);
		if (youTubeBridge != null && video.find()) {
			show("https://youtu.be/" + video.group(1), "Scan this code to watch the video on your phone.", "It is on YouTube, which cannot be played here.");
			// the app's loading screen stays in front until it knows a duration
			callYouTubeBridge("sendVideoDuration", "1");
			callYouTubeBridge("sendStateChange", "PLAYING");
		}
	}

	/** a page that an app opens in the browser, see ContextImpl.startActivity() */
	public void internalShowLink(String url) {
		show(url, "Scan this code to open the page on your phone.", "Press B to go back.");
	}

	private void show(String url, String... text) {
		code = native_code(url);
		if (code == null) // of nearly 3000 letters
			throw new IllegalArgumentException("the address is too long for a QR code");
		this.text = text;
		invalidate();
	}

	/** The page of a YouTube player: with the answers it would give, the app says which video it wants. */
	public void loadDataWithBaseURL(String baseUrl, String data, String mimeType, String encoding, String historyUrl) {
		if (youTubeBridge == null)
			throw new UnsupportedOperationException("there is no browser to show a page");
		callYouTubeBridge("sendYouTubeIFrameAPIReady");
		callYouTubeBridge("sendReady");
	}

	private void callYouTubeBridge(String method, String... arguments) {
		try {
			Class<?>[] types = new Class<?>[arguments.length];
			Arrays.fill(types, String.class);
			youTubeBridge.getClass().getMethod(method, types).invoke(youTubeBridge, (Object[])arguments);
		} catch (ReflectiveOperationException e) {
			throw new IllegalStateException(e);
		}
	}

	public void stopLoading() {}

	public void onPause() {}

	public void onResume() {}

	public boolean isPaused() {
		return false;
	}

	public void resumeTimers() {}

	public void evaluateJavascript(String script, ValueCallback resultCallback) {}

	public static void setWebContentsDebuggingEnabled(boolean enabled) {}

	public void clearFormData() {}

	public void clearHistory() {}

	public void clearMatches() {}

	public void clearSslPreferences() {}

	public void clearCache(boolean includeDiskFiles) {}

	// directly accessed by androidx WebViewGlueCommunicator to get ClassLoader
	private static Object getFactory() {
		return new Object();
	}

	public void removeJavascriptInterface(String name) {}

	private static native byte[] native_code(String text);
}
