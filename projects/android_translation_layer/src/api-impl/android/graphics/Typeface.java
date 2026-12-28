package android.graphics;

import android.content.res.AssetManager;
import android.util.Log;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicLong;

public class Typeface {
	private static final AtomicLong next_instance = new AtomicLong(1);

	// Style
	public static final int NORMAL = 0;
	public static final int BOLD = 1;
	public static final int ITALIC = 2;
	public static final int BOLD_ITALIC = 3;

	/**
	 * The default NORMAL typeface object
	 */
	public static final Typeface DEFAULT = create((String)null, 0);
	/**
	 * The default BOLD typeface object. Note: this may be not actually be
	 * bold, depending on what fonts are installed. Call getStyle() to know
	 * for sure.
	 */
	public static final Typeface DEFAULT_BOLD = create((String)null, BOLD);
	/**
	 * The NORMAL style of the default sans serif typeface.
	 */
	public static final Typeface SANS_SERIF = create((String)null, 0);
	/**
	 * The NORMAL style of the default serif typeface.
	 */
	public static final Typeface SERIF = create("serif", 0);
	/**
	 * The NORMAL style of the default monospace typeface.
	 */
	public static final Typeface MONOSPACE = create("monospace", 0);

	public long native_instance = next_instance.getAndIncrement(); // read by androidx, which only compares it

	/** What Pango looks for; a null family is the default one. */
	final String family;
	final int weight;
	final boolean italic;
	/** The app's own fonts to choose from; null for the system's, among which Pango chooses. */
	private final ArrayList<FontFamily.Font> fonts;
	/** The weight that bold is added to. */
	private final int base_weight;
	private final int style;

	private Typeface(String family, ArrayList<FontFamily.Font> fonts, int base_weight, int style) {
		this(family, fonts, base_weight, style, (style & BOLD) != 0 ? Math.min(base_weight + 300, 1000) : base_weight, (style & ITALIC) != 0);
	}

	private Typeface(String family, ArrayList<FontFamily.Font> fonts, int base_weight, int style, int weight, boolean italic) {
		this.fonts = fonts;
		this.base_weight = base_weight;
		this.style = style;
		if (fonts != null) {
			FontFamily.Font font = closest(fonts, weight, italic);
			family = font.name;
			// Fontconfig makes a light font bold and an upright one italic if it is asked for that (90-synthetic.conf)
			weight = weight >= 600 && weight - font.weight >= 200 ? 700 : font.own_weight;
			italic = font.own_italic || italic && !font.italic;
		}
		this.family = family;
		this.weight = weight;
		this.italic = italic;
	}

	/** As Android's Minikin does. */
	private static FontFamily.Font closest(ArrayList<FontFamily.Font> fonts, int weight, boolean italic) {
		FontFamily.Font best = null;
		int least = 0;
		for (FontFamily.Font font : fonts) {
			int distance = Math.abs(font.weight - weight) + (font.italic != italic ? 200 : 0);
			if (best == null || distance < least) {
				best = font;
				least = distance;
			}
		}
		return best;
	}

	static byte[] readAll(InputStream in) throws IOException {
		try (InputStream stream = in) {
			ByteArrayOutputStream out = new ByteArrayOutputStream(Math.max(stream.available(), 32));
			byte[] buffer = new byte[65536];
			for (int n; (n = stream.read(buffer)) > 0;)
				out.write(buffer, 0, n);
			return out.toByteArray();
		}
	}

	/** Default if it is not a font. */
	private static Typeface load(InputStream font) throws IOException {
		FontFamily family = new FontFamily();
		family.addFont(font, -1, -1);
		return createFromFamiliesWithDefault(new FontFamily[] {family});
	}

	public static Typeface createFromAsset(AssetManager mgr, String path) {
		try {
			return load(mgr.open(path));
		} catch (IOException e) {
			throw new RuntimeException("Font asset not found " + path, e);
		}
	}

	public static Typeface create(String family_name, int style) {
		if (family_name == null || family_name.equals("sans-serif"))
			return new Typeface(null, null, 400, style);
		int weight = 400;
		for (Object[] variant : new Object[][] {{"-thin", 100}, {"-light", 300}, {"-medium", 500}, {"-black", 900}}) {
			if (family_name.startsWith("sans-serif") && family_name.endsWith((String)variant[0])) {
				weight = (Integer)variant[1];
				family_name = family_name.substring(0, family_name.length() - ((String)variant[0]).length());
			}
		}
		if (family_name.equals("sans-serif-condensed"))
			return new Typeface("Roboto Condensed", null, weight, style);
		return new Typeface(family_name.equals("sans-serif") ? null : family_name, null, weight, style);
	}

	public static Typeface create(Typeface typeface, int style) {
		if (typeface == null)
			typeface = DEFAULT;
		return typeface.style == style ? typeface : new Typeface(typeface.family, typeface.fonts, typeface.base_weight, style);
	}

	public static Typeface create(Typeface typeface, int weight, boolean italic) {
		if (typeface == null)
			typeface = DEFAULT;
		return new Typeface(typeface.family, typeface.fonts, weight, styleOf(weight, italic), weight, italic);
	}

	private static int styleOf(int weight, boolean italic) {
		return (weight >= 600 ? BOLD : NORMAL) | (italic ? ITALIC : NORMAL);
	}

	public static Typeface createFromFile(String path) {
		return createFromFile(new File(path));
	}

	public static Typeface createFromFile(File file) {
		try {
			return load(new FileInputStream(file));
		} catch (IOException e) {
			Log.e("Typeface", "can't read a font", e);
			return DEFAULT;
		}
	}

	public int getStyle() {
		return style;
	}

	public int getWeight() {
		return weight;
	}

	public final boolean isBold() {
		return (style & BOLD) != 0;
	}

	public final boolean isItalic() {
		return (style & ITALIC) != 0;
	}

	public static Typeface defaultFromStyle(int style) {
		return create((String)null, style);
	}

	public static Typeface createFromFamiliesWithDefault(FontFamily[] families) {
		for (FontFamily family : families) {
			if (!family.fonts.isEmpty()) {
				FontFamily.Font first = closest(family.fonts, 400, false);
				return new Typeface(null, family.fonts, 400, styleOf(first.weight, first.italic));
			}
		}
		return DEFAULT;
	}

	/** The weight and italic are the first font's if negative. */
	public static Typeface createFromFamiliesWithDefault(FontFamily[] families, int weight, int italic) {
		Typeface typeface = createFromFamiliesWithDefault(families);
		return weight < 0 && italic < 0 ? typeface : create(typeface, weight < 0 ? typeface.weight : weight, italic < 0 ? typeface.isItalic() : italic == 1);
	}

	public static class Builder {
		private Typeface typeface;

		public Builder(AssetManager mgr, String path) {
			try {
				typeface = load(mgr.open(path));
			} catch (IOException e) {
				Log.e("Typeface", "can't read a font", e);
			}
		}

		public Builder setFontVariationSettings(String settings) {
			return this;
		}

		public Typeface build() {
			return typeface;
		}
	}

	static native String native_load(byte[] font);
}
