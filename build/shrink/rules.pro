# what of Java's core library stays besides what shrink.sh finds. Nothing is renamed or rewritten
-dontobfuscate
-dontoptimize
-dontwarn **
-ignorewarnings
-keepattributes *
# the runtime's own
-keep class java.lang.** { *; }
-keep class dalvik.** { *; }
-keepclasseswithmembers,includedescriptorclasses class * { native <methods>; }
# found by names that are put together while the app runs: ciphers, digests, certificates...
-keep class com.android.org.bouncycastle.jcajce.provider.** { *; }
-keep class com.android.org.bouncycastle.jce.provider.** { *; }
# HttpURLConnection looks for some of its methods by name, and goes on without them: resuming connections with tickets is one
-keep class com.wolfssl.provider.jsse.WolfSSLSocket { public *; }
# reached by reflection or through sun.misc.Unsafe
-keepclassmembers class * { <fields>; <init>(); }
-keepclassmembers enum * { public static **[] values(); public static ** valueOf(java.lang.String); }
-keepclassmembers class * implements java.io.Serializable {
	private void writeObject(java.io.ObjectOutputStream);
	private void readObject(java.io.ObjectInputStream);
	java.lang.Object writeReplace();
	java.lang.Object readResolve();
}
