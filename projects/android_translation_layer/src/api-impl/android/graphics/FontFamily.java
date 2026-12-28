package android.graphics;

import android.content.res.AssetManager;
import android.graphics.fonts.FontVariationAxis;
import android.util.Log;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.ArrayList;

public class FontFamily {
	/** A file: what Pango knows it by, and the weight and style that the app wants it for. */
	static class Font {
		final String name;
		final int own_weight;
		final boolean own_italic;
		final int weight;
		final boolean italic;

		private Font(String[] description, int weight, int italic) {
			name = description[2];
			own_weight = Integer.parseInt(description[0]);
			own_italic = description[1].equals("1");
			this.weight = weight > 0 ? weight : own_weight;
			this.italic = italic < 0 ? own_italic : italic == 1;
		}
	}

	final ArrayList<Font> fonts = new ArrayList<>();

	// The app takes false for a failure, and then loads the font again for every text view.
	private boolean add(byte[] font, int weight, int italic) {
		String description = Typeface.native_load(font);
		if (description != null)
			fonts.add(new Font(description.split(" ", 3), weight, italic));
		return description != null;
	}

	/** Not in Android; for fonts among the resources and in files. The weight and italic are the font's own if negative. */
	public boolean addFont(InputStream font, int weight, int italic) throws IOException {
		return add(Typeface.readAll(font), weight, italic);
	}

	public boolean addFontWeightStyle(String path, int weight, boolean italic) {
		try {
			return addFont(new FileInputStream(path), weight, italic ? 1 : 0);
		} catch (IOException e) {
			Log.e("FontFamily", "can't read a font", e);
			return false;
		}
	}

	public boolean addFontFromAssetManager(AssetManager mgr, String path, int cookie, boolean isAsset, int ttcIndex, int weight, int isItalic, FontVariationAxis[] axes) {
		try {
			return addFont(isAsset ? mgr.open(path) : mgr.openNonAsset(cookie, path, AssetManager.ACCESS_STREAMING), weight, isItalic);
		} catch (IOException e) {
			Log.e("FontFamily", "can't read a font", e);
			return false;
		}
	}

	public boolean addFontFromBuffer(ByteBuffer font, int ttcIndex, FontVariationAxis[] axes, int weight, int italic) {
		byte[] data = new byte[font.remaining()];
		font.duplicate().get(data);
		return add(data, weight, italic);
	}

	public boolean freeze() { return !fonts.isEmpty(); }

	public void abortCreation() {}
}
