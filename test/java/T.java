// T.java: parts of Java's core library which the app's walks do not reach, each with what it has to give. No lambdas here: as in the app, whose compiler takes them out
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
	static final Function<String, Stream<String>> TWICE = new Function<String, Stream<String>>() { public Stream<String> apply(String s) { return Stream.of(s, s); } };

	static int at(String zone, int year, int month) { return TimeZone.getTimeZone(zone).getOffset(new Date(year - 1900, month, 15).getTime()); }

	public static void main(String[] args) {
		// lambdas in the core library itself
		is("a list sorted by a key, backwards", "[ccc, bb, a]", new Part() { public Object run() {
			List<String> l = new ArrayList<>(Arrays.asList("bb", "ccc", "a")); l.sort(Comparator.comparing(LENGTH).reversed()); return l; } });
		is("a stream filtered, joined", "bb+a", new Part() { public Object run() { return Stream.of("bb", "ccc", "a").filter(SHORT).collect(Collectors.joining("+")); } });
		is("a stream of streams, as a list", "[2, 2, 1, 1]", new Part() { public Object run() { return Arrays.asList("bb", "a").stream().flatMap(TWICE).map(LENGTH).collect(Collectors.toList()); } });
		is("groups", "{1=[a], 2=[bb, cc]}", new Part() { public Object run() { return Stream.of("bb", "a", "cc").collect(Collectors.groupingBy(LENGTH)); } });
		// time zones: New York's in winter and summer, one that has had no summer time since 2022, one long after the last change that is listed, an old name, and one that is none
		is("offsets", "-18000000 -14400000 -21600000 39600000 -36000000", new Part() { public Object run() { return at("America/New_York", 2026, 0) + " " + at("America/New_York", 2026, 6) + " "
			+ at("America/Mexico_City", 2026, 6) + " " + at("Australia/Sydney", 2060, 0) + " " + at("US/Hawaii", 2026, 6); } });
		is("a zone's names", "Eastern Standard Time, MEZ, true", new Part() { public Object run() { TimeZone z = TimeZone.getTimeZone("America/New_York");
			return z.getDisplayName(Locale.US) + ", " + TimeZone.getTimeZone("Europe/Berlin").getDisplayName(false, TimeZone.SHORT, Locale.GERMANY) + ", " + z.useDaylightTime(); } });
		is("a zone that is none, and one by hand", "GMT GMT+05:30", new Part() { public Object run() { return TimeZone.getTimeZone("Mars/Base").getID() + " " + TimeZone.getTimeZone("GMT+5:30").getID(); } });
		is("a time written and read", "2026-07-04 08:30 -0600, 1783175400000", new Part() { public Object run() throws Exception {
			java.text.SimpleDateFormat f = new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm Z", Locale.US); f.setTimeZone(TimeZone.getTimeZone("America/Mexico_City"));
			String s = f.format(new Date(1783175400000L)); return s + ", " + f.parse(s).getTime(); } });
		is("a calendar's hour that the change skips", "2026-03-08 3:30, 3600000", new Part() { public Object run() { Calendar c = new GregorianCalendar(TimeZone.getTimeZone("America/New_York"), Locale.US); c.clear();
			c.set(2026, 2, 8, 2, 30); c.getTimeInMillis(); return String.format(Locale.US, "%tF %tk:%tM, %d", c, c, c, c.get(Calendar.DST_OFFSET)); } });
		is("java.time", "2026-07-04T08:30-06:00[America/Mexico_City]", new Part() { public Object run() { return java.time.Instant.ofEpochMilli(1783175400000L).atZone(java.time.ZoneId.of("America/Mexico_City")); } });
		is("the time zones' version", "2026f", new Part() { public Object run() { return android.icu.util.TimeZone.getTZDataVersion(); } });
		System.exit(failed == 0 ? 0 : 1);
	}
}
