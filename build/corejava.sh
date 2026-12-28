# corejava.sh: Java's core library, from projects/art_standalone, in one jar, out/corejava/core.jar: Android's (libcore, ICU), OkHttp, Bouncy Castle and Java's side of wolfSSL. out/corejava/classes.jar: the same for Java's compiler
# ICU's data is only what something here calls, with one word in place of its dictionary of Chinese and Japanese (cjdict.dict), which only finds where a word ends when text is selected
set -eE -o pipefail; P=$PWD/projects/art_standalone O=$PWD/out/corejava D=$PWD/out/downloads; rm -rf $O; mkdir -p $O/{none,classes}; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk
find $P/{libcore,external} -name '*.java' | sort > $O/sources
javac -nowarn -encoding UTF-8 -source 8 -target 8 -proc:none -XDignore.symbol.file -bootclasspath $O/none -extdirs $O/none -sourcepath $O/none -d $O/classes @$O/sources
(cd $O/classes; zip -q -r -0 ../classes.jar .)   # D8 takes no folder. It writes the lambdas out as classes: the runtime makes none
java -Xmx3g -cp $D/r8.jar com.android.tools.r8.D8 --release --min-api 26 --android-platform-build --output $O $O/classes.jar
zip -q -j $O/core.jar $O/classes.dex
for d in $P/libcore/{luni/src/main/java,ojluni/src/main/resources} $P/external/icu/android_icu4j/resources; do (cd $d; find . -type f ! -name '*.java' | sort | zip -q -@ $O/core.jar); done
(cd $O; I=android/icu/impl/data/icudt58b; mkdir -p $I; cp $D/zoneinfo64.res $I/; zip -q core.jar $I/zoneinfo64.res; rm -r android)   # the time zones
rm -r $O/{none,classes,classes.dex}; ls -la $O/core.jar
