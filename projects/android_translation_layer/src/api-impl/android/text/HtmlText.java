package android.text;

import android.graphics.Color;
import android.graphics.Typeface;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.StrikethroughSpan;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;
import android.text.style.URLSpan;
import android.text.style.UnderlineSpan;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Turns the simple HTML of descriptions and subtitles into styled text. */
class HtmlText {
	private static final float[] HEADING_SIZES = {1.5f, 1.4f, 1.3f, 1.2f, 1.1f, 1f};
	private static final Pattern ATTRIBUTE = Pattern.compile("([a-zA-Z-]+)\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))");
	private static final Map<String, String> ENTITIES = new HashMap<>();
	static {
		String[] pairs = {
			"amp", "&", "lt", "<", "gt", ">", "quot", "\"", "apos", "'", "nbsp", "\u00a0", "copy", "\u00a9", "reg", "\u00ae",
			"deg", "\u00b0", "middot", "\u00b7", "laquo", "\u00ab", "raquo", "\u00bb", "frac12", "\u00bd", "times", "\u00d7",
			"iexcl", "\u00a1", "iquest", "\u00bf", "pound", "\u00a3", "euro", "\u20ac", "trade", "\u2122", "bull", "\u2022",
			"hellip", "\u2026", "ndash", "\u2013", "mdash", "\u2014", "lsquo", "\u2018", "rsquo", "\u2019", "ldquo", "\u201c",
			"rdquo", "\u201d", "agrave", "\u00e0", "aacute", "\u00e1", "acirc", "\u00e2", "auml", "\u00e4", "ccedil", "\u00e7",
			"egrave", "\u00e8", "eacute", "\u00e9", "ecirc", "\u00ea", "euml", "\u00eb", "iacute", "\u00ed", "icirc", "\u00ee",
			"ntilde", "\u00f1", "oacute", "\u00f3", "ocirc", "\u00f4", "ouml", "\u00f6", "uacute", "\u00fa", "uuml", "\u00fc",
			"szlig", "\u00df"
		};
		for (int i = 0; i < pairs.length; i += 2)
			ENTITIES.put(pairs[i], pairs[i + 1]);
	}

	private static class OpenTag {
		String name;
		int start;
		List<Object> spans = new ArrayList<>();
	}

	private final String source;
	private final int flags;
	private final SpannableStringBuilder out = new SpannableStringBuilder();
	private final List<OpenTag> open = new ArrayList<>();

	HtmlText(String source, int flags) {
		this.source = source;
		this.flags = flags;
	}

	Spanned parse() {
		int at = 0;
		while (at < source.length()) {
			char c = source.charAt(at);
			if (c == '<' && at + 1 < source.length() && (Character.isLetter(source.charAt(at + 1)) || "/!?".indexOf(source.charAt(at + 1)) >= 0)) {
				boolean comment = source.startsWith("<!--", at);
				int end = source.indexOf(comment ? "-->" : ">", at);
				if (end < 0)
					break;
				if (!comment)
					tag(source.substring(at + 1, end));
				at = end + (comment ? 3 : 1);
			} else if (c == '&') {
				int end = source.indexOf(';', at);
				String entity = end < 0 ? null : entity(source.substring(at + 1, end));
				out.append(entity != null ? entity : "&");
				at = entity != null ? end + 1 : at + 1;
			} else {
				if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
					char before = out.length() == 0 ? '\n' : out.charAt(out.length() - 1);
					if (before != ' ' && before != '\n')
						out.append(' ');
				} else {
					out.append(c);
				}
				at++;
			}
		}
		while (!open.isEmpty())
			close(open.size() - 1);
		return out;
	}

	private static String entity(String name) {
		if (!name.startsWith("#"))
			return ENTITIES.get(name);
		try {
			boolean hex = name.startsWith("#x") || name.startsWith("#X");
			int code = Integer.parseInt(name.substring(hex ? 2 : 1), hex ? 16 : 10);
			return Character.isValidCodePoint(code) ? new String(Character.toChars(code)) : null;
		} catch (NumberFormatException e) { // no entity: "&" is shown as it stands
			return null;
		}
	}

	private void tag(String text) {
		boolean closing = text.startsWith("/");
		int from = closing ? 1 : 0, to = from;
		while (to < text.length() && Character.isLetterOrDigit(text.charAt(to)))
			to++;
		String name = text.substring(from, to).toLowerCase(Locale.ROOT);
		if (name.equals("br")) {
			out.append('\n');
			return;
		}
		int newlines = newlines(name);
		if (newlines > 0)
			separate(newlines);
		if (closing) {
			for (int i = open.size() - 1; i >= 0; i--)
				if (open.get(i).name.equals(name)) {
					close(i);
					break;
				}
		} else if (!text.endsWith("/")) {
			OpenTag tag = new OpenTag();
			tag.name = name;
			addSpans(tag, text.substring(to));
			tag.start = out.length();
			open.add(tag);
		}
	}

	/** The line ends around a paragraph: with a flag of Html.FROM_HTML_SEPARATOR_LINE_BREAK_* one, else two. */
	private int newlines(String name) {
		if (name.equals("p"))
			return (flags & 1) != 0 ? 1 : 2;
		if (name.length() == 2 && name.charAt(0) == 'h' && name.charAt(1) >= '1' && name.charAt(1) <= '6')
			return (flags & 2) != 0 ? 1 : 2;
		if (name.equals("li"))
			return 1;
		if (name.equals("ul") || name.equals("ol"))
			return (flags & 8) != 0 ? 1 : 2;
		if (name.equals("div"))
			return (flags & 32) != 0 ? 1 : 2;
		if (name.equals("blockquote"))
			return (flags & 16) != 0 ? 1 : 2;
		return 0;
	}

	private void separate(int newlines) {
		int length = out.length(), present = 0;
		while (present < length && out.charAt(length - 1 - present) == '\n')
			present++;
		for (int i = present; length > 0 && i < newlines; i++)
			out.append('\n');
	}

	private void addSpans(OpenTag tag, String attributes) {
		List<Object> spans = tag.spans;
		switch (tag.name) {
			case "b":
			case "strong":
				spans.add(new StyleSpan(Typeface.BOLD));
				break;
			case "i":
			case "em":
			case "cite":
			case "dfn":
				spans.add(new StyleSpan(Typeface.ITALIC));
				break;
			case "u":
				spans.add(new UnderlineSpan());
				break;
			case "s":
			case "strike":
			case "del":
				spans.add(new StrikethroughSpan());
				break;
			case "big":
				spans.add(new RelativeSizeSpan(1.25f));
				break;
			case "small":
				spans.add(new RelativeSizeSpan(0.8f));
				break;
			case "tt":
				spans.add(new TypefaceSpan("monospace"));
				break;
			case "h1":
			case "h2":
			case "h3":
			case "h4":
			case "h5":
			case "h6":
				spans.add(new RelativeSizeSpan(HEADING_SIZES[tag.name.charAt(1) - '1']));
				spans.add(new StyleSpan(Typeface.BOLD));
				break;
			case "a":
			case "font":
				Matcher matcher = ATTRIBUTE.matcher(attributes);
				while (matcher.find()) {
					String value = matcher.group(2) != null ? matcher.group(2) : matcher.group(3) != null ? matcher.group(3) : matcher.group(4);
					String attribute = matcher.group(1).toLowerCase(Locale.ROOT);
					if (tag.name.equals("a") && attribute.equals("href"))
						spans.add(new URLSpan(value));
					else if (tag.name.equals("font") && attribute.equals("face"))
						spans.add(new TypefaceSpan(value));
					else if (tag.name.equals("font") && attribute.equals("color") && !value.isEmpty())
						addColor(spans, value);
				}
				break;
		}
	}

	private static void addColor(List<Object> spans, String value) {
		try {
			spans.add(new ForegroundColorSpan(Color.parseColor(value.matches("[0-9a-fA-F]{6}") ? "#" + value : value)));
		} catch (IllegalArgumentException e) { // not a colour: the text keeps the one it has, as on Android
		}
	}

	private void close(int index) {
		OpenTag tag = open.remove(index);
		if (tag.start < out.length())
			for (Object span : tag.spans)
				out.setSpan(span, tag.start, out.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
	}
}
