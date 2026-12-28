# corejava.sh: Java's core library, from projects/art_standalone, in one jar, out/corejava/core.jar: Android's (libcore, ICU), OkHttp, Bouncy Castle and Java's side of wolfSSL
# ICU's data is only what something here calls, with one word in place of its dictionary of Chinese and Japanese (cjdict.dict), which only finds where a word ends when text is selected
set -eE -o pipefail; P=$PWD/projects/art_standalone O=$PWD/out/corejava; rm -rf $O; mkdir -p $O/{none,classes}; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk
find $P/{libcore,external} -name '*.java' | sort > $O/sources
javac -nowarn -encoding UTF-8 -source 8 -target 8 -proc:none -XDignore.symbol.file -bootclasspath $O/none -extdirs $O/none -sourcepath $O/none -d $O/classes @$O/sources
java -Xmx2g -cp /usr/lib/java/dx.jar com.android.dx.command.Main --dex --core-library --min-sdk-version=26 --output=$O/classes.dex $O/classes
zip -q -j $O/core.jar $O/classes.dex
for d in $P/libcore/{luni/src/main/java,ojluni/src/main/resources} $P/external/icu/android_icu4j/resources; do (cd $d; find . -type f ! -name '*.java' | sort | zip -q -@ $O/core.jar); done
rm -r $O/{none,classes,classes.dex}; ls -la $O/core.jar
