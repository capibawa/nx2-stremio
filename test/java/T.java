// T.java: parts of Java's core library which the app's walks do not reach, each with what it has to give. Only what Stremio calls, too: the image has nothing else (shrink.sh). No lambdas here: as in the app, whose compiler takes them out
import java.util.*;
import java.util.function.*;
import java.util.stream.*;

public class T {
	interface Part { Object run() throws Throwable; }
	static int failed;

	static void is(String name, String wanted, Part part) {
		String got;
		try { got = String.valueOf(part.run()); } catch (Throwable t) { t.printStackTrace(); got = t.toString(); }
		boolean ok = got.equals(wanted);
		if (!ok) failed++;
		System.err.println((ok ? "ok: " : "FAILED: ") + name + ": " + got + (ok ? "" : ", not " + wanted));
	}

	static final Function<String, Integer> LENGTH = new Function<String, Integer>() { public Integer apply(String s) { return s.length(); } };
	static final Predicate<String> SHORT = new Predicate<String>() { public boolean test(String s) { return s.length() < 3; } };
	static final Function<String, Stream<String>> TWICE = new Function<String, Stream<String>>() { public Stream<String> apply(String s) { return Arrays.asList(s, s).stream(); } };

	static int at(String zone, int year, int month) { return TimeZone.getTimeZone(zone).getOffset(new Date(year - 1900, month, 15).getTime()); }

	public static void main(String[] args) {
		// lambdas in the core library itself
		is("a list sorted by a key, backwards", "[ccc, bb, a]", new Part() { public Object run() {
			List<String> l = new ArrayList<>(Arrays.asList("bb", "ccc", "a")); l.sort(Comparator.comparing(LENGTH).reversed()); return l; } });
		is("a stream filtered, joined", "bb+a", new Part() { public Object run() { return Arrays.asList("bb", "ccc", "a").stream().filter(SHORT).collect(Collectors.joining("+")); } });
		is("a stream of streams, as a list", "[2, 2, 1, 1]", new Part() { public Object run() { return Arrays.asList("bb", "a").stream().flatMap(TWICE).map(LENGTH).collect(Collectors.toList()); } });
		// time zones: New York's in winter and summer, one that has had no summer time since 2022, one long after the last change that is listed, an old name, and one that is none
		is("offsets", "-18000000 -14400000 -21600000 39600000 -36000000", new Part() { public Object run() { return at("America/New_York", 2026, 0) + " " + at("America/New_York", 2026, 6) + " "
			+ at("America/Mexico_City", 2026, 6) + " " + at("Australia/Sydney", 2060, 0) + " " + at("US/Hawaii", 2026, 6); } });
		is("a zone's names", "Eastern Standard Time, GMT+01:00, true", new Part() { public Object run() { TimeZone z = TimeZone.getTimeZone("America/New_York");
			return z.getDisplayName(false, TimeZone.LONG, Locale.US) + ", " + TimeZone.getTimeZone("Europe/Berlin").getDisplayName(false, TimeZone.SHORT, Locale.GERMANY) + ", " + z.useDaylightTime(); } });
		is("a zone that is none, and one by hand", "GMT GMT+05:30", new Part() { public Object run() { return TimeZone.getTimeZone("Mars/Base").getID() + " " + TimeZone.getTimeZone("GMT+5:30").getID(); } });
		is("equal zones, and one that is not", "true true false", new Part() { public Object run() { TimeZone z = TimeZone.getTimeZone("Europe/Paris");
			return z.equals(TimeZone.getTimeZone("Europe/Paris")) + " " + z.clone().equals(z) + " " + z.equals(TimeZone.getTimeZone("Europe/Berlin")); } });
		is("a time written and read", "2026-07-04 08:30 -0600, 1783175400000", new Part() { public Object run() throws Exception {
			java.text.SimpleDateFormat f = new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm Z", Locale.US); f.setTimeZone(TimeZone.getTimeZone("America/Mexico_City"));
			String s = f.format(new Date(1783175400000L)); return s + ", " + f.parse(s).getTime(); } });
		is("a calendar's hour that the change skips", "2026-03-08 3:30, 3600000", new Part() { public Object run() { Calendar c = new GregorianCalendar(TimeZone.getTimeZone("America/New_York"), Locale.US); c.clear();
			c.set(2026, 2, 8, 2, 30); c.getTimeInMillis(); return String.format(Locale.US, "%tF %tk:%tM, %d", c, c, c, c.get(Calendar.DST_OFFSET)); } });
		// what works without data that the image does not have
		is("Greek capitals", "\u039a\u0391\u039b\u0397\u039c\u0395\u03a1\u0391", new Part() { public Object run() { return "\u039a\u03b1\u03bb\u03b7\u03bc\u03ad\u03c1\u03b1".toUpperCase(new Locale("el")); } });
		is("words, Thai without a dictionary", "4 5 14", new Part() { public Object run() { java.text.BreakIterator b = java.text.BreakIterator.getWordInstance(new Locale("th"));
			b.setText("film \u0e2a\u0e27\u0e31\u0e2a\u0e14\u0e35\u0e04\u0e23\u0e1a"); return b.next() + " " + b.next() + " " + b.next(); } });
		is("an amount", "12.50 USD, 12,50", new Part() { public Object run() { return new java.text.DecimalFormat("0.0 \u00a4\u00a4", java.text.DecimalFormatSymbols.getInstance(Locale.US)).format((Object)12.5) + ", "
			+ String.format(Locale.GERMANY, "%.2f", 12.5); } });
		is("the time zones' version", "2026f", new Part() { public Object run() { return android.icu.util.TimeZone.getTZDataVersion(); } });
		is("what HttpURLConnection looks for by name", "3", new Part() { public Object run() throws Exception { Class<?> c = Class.forName("com.wolfssl.provider.jsse.WolfSSLSocket"); int n = 0;
			for (java.lang.reflect.Method m : c.getMethods()) if (Arrays.asList("setUseSessionTickets", "setAlpnProtocols", "getAlpnSelectedProtocol").contains(m.getName())) n++; return n; } });
		System.exit(failed == 0 ? 0 : 1);
	}
}
