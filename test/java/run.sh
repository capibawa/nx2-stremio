# run.sh: Java's core library as it is in the image (T.java), in the container tools
set -e -o pipefail; O=$PWD/out/image-java C=$PWD/out/corejava/classes.jar; rm -rf out/image-java; cp -al out/image $O; mkdir -p $O/t /tmp/t
bash build/cc64.sh -O2 -Wall -I projects/art_standalone/libnativehelper/include/nativehelper -o $O/t/start test/java/start.c -Lout/art -lart -Wl,--allow-shlib-undefined
javac -nowarn -source 8 -target 8 -Xlint:-options -bootclasspath $C -d /tmp/t test/java/T.java
java -cp out/downloads/r8.jar com.android.tools.r8.D8 --min-api 26 --lib $C --output $O/t/t.jar /tmp/t/*.class
ANDROID_ROOT=/usr ANDROID_DATA=/tmp timeout 60 bash build/inroot.sh $O /lib/ld-musl-aarch64.so.1 --library-path /usr/lib/art:/usr/lib --preload /usr/lib/libcshim.so.0 /t/start /t/t.jar
