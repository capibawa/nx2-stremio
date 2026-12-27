# corejava.sh IN OUT: Java's core library core-oj with the classes that art_standalone's patch changes in place of Alpine's
set -eE -o pipefail; C=/tmp/corejava; mkdir -p $C/{classes,jar}; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk
javac -nowarn -source 8 -target 8 -bootclasspath out/downloads/android-34.jar -d $C/classes projects/art_standalone/libcore/ojluni/src/main/java/java/util/{AbstractMap,ArrayList}.java
dx --dex --core-library --min-sdk-version=26 --output=$C/changed.dex $C/classes; cp $1 $C/out.jar; unzip -q $1 classes.dex -d $C/jar
java -cp /usr/lib/java/dx.jar com.android.dx.merge.DexMerger $C/classes.dex $C/changed.dex $C/jar/classes.dex   # of a class that is in both, the first
zip -q -j $C/out.jar $C/classes.dex; mv $C/out.jar $2
