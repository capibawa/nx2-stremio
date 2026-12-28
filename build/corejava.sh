# corejava.sh IN OUT: the jars of Java's core library with the classes that art_standalone's patch changes in place of Alpine's
set -eE -o pipefail; C=/tmp/corejava L=projects/art_standalone/libcore; mkdir -p $C/hidden; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk
# what StringFactory calls and Android's jar for apps leaves out
cat > $C/lang.java <<'J'
package java.lang;
class StringBuffer { native char[] getValue(); native int length(); }
class StringBuilder { native char[] getValue(); native int length(); }
class StringIndexOutOfBoundsException extends RuntimeException { StringIndexOutOfBoundsException(int length, int offset, int count) {} }
J
cat > $C/Charset.java <<'J'
package java.nio.charset;
public class Charset {
	public static native Charset defaultCharset();
	public static native Charset forNameUEE(String name) throws java.io.UnsupportedEncodingException;
	public native String name();
	public native java.nio.CharBuffer decode(java.nio.ByteBuffer bytes);
}
J
J="javac -nowarn -source 8 -target 8 -implicit:none" A=out/downloads/android-34.jar; $J -bootclasspath $A -d $C/hidden $C/{lang,Charset}.java
change() {   # NAME JAVAC'S OPTIONS AND THE SOURCES
	local D=$C/$1 N=$1-hostdex.jar; shift; mkdir -p $D/{classes,jar}; $J -d $D/classes "$@"
	dx --dex --core-library --min-sdk-version=26 --output=$D/changed.dex $D/classes; cp $IN/$N $D/out.jar; unzip -q $IN/$N classes.dex -d $D/jar
	java -cp /usr/lib/java/dx.jar com.android.dx.merge.DexMerger $D/classes.dex $D/changed.dex $D/jar/classes.dex   # of a class that is in both, the first
	zip -q -j $D/out.jar $D/classes.dex; mv $D/out.jar $OUT/$N
}
IN=$1 OUT=$2
change core-oj -bootclasspath $A $L/ojluni/src/main/java/java/util/{AbstractMap,ArrayList}.java
change core-libart -bootclasspath $C/hidden:$A -sourcepath $L/luni/src/main/java:$L/libart/src/main/java $L/libart/src/main/java/java/lang/StringFactory.java
