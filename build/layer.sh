# layer.sh java|c: the Android layer, by its own meson.build, for ARM64, in out/layer/b
# java: its Java, twice: as it is, to see what Stremio names and the layer lacks, then with a stand-in for each of those, which says so in the log when it is called
# c: its C code, with the headers that the Java's compiler has written
set -eE -o pipefail; L=out/layer; S=$L/src B=$L/b D=out/downloads J=out/corejava/core.jar; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk
copy() { rsync -a --delete --exclude=/.git --exclude=/src/api-impl-jni/generated_headers "$@" projects/android_translation_layer/ $S/; }
case $1 in
java)
	rm -rf $L; mkdir -p $S; copy
	meson setup $B $S --cross-file build/layer/cross.txt --buildtype=debugoptimized --prefix=/usr -Dgx=$PWD/projects/chromium-nx/gx -Dbionic=$PWD/out/bionic \
		-Dasm_jar_path=$PWD/$D/asm.jar -Dasm_tree_jar_path=$PWD/$D/asm-tree.jar -Dgetopt_jar_path=$PWD/$D/getopt.jar -Dr8_jar_path=$PWD/$D/r8.jar -Dcore_jar_path=$PWD/out/corejava/classes.jar
	ninja -C $B api-impl.jar ghax.jar
	python3 -I build/layer/missing.py $D/stremio.apk $J $B/ghax.jar $B/api-impl.jar > $L/missing.txt
	python3 -I build/layer/supers.py $D/android-34.jar $D/stremio.apk $B/api-impl.jar $B/ghax.jar $J >> $L/missing.txt 2> $L/by-hand.txt
	rm -rf $B/src/api-impl $B/api-impl.jar
	python3 -I build/layer/classes.py $D/android-24.jar $L/missing.txt $S/src/api-impl build/layer/refused.txt
	python3 -I build/layer/stubs.py $L/missing.txt $S/src/api-impl build/layer/refused.txt
	ninja -C $B api-impl.jar ghax.jar gstub.jar 2>&1 | tee $L/ninja.log || {
		grep -oP '/\S+\.java:\d+(?=: error)' $L/ninja.log | sort -u | while IFS=: read -r file line; do sed -n "${line}s|.*// \(android/\)|\1|p" $file; done > $L/refused.txt
		[ ! -s $L/refused.txt ] || { echo "The compiler refuses these stand-ins. Add them to build/layer/refused.txt, or write them in projects/android_translation_layer:"; cat $L/refused.txt; }; exit 1; };;
c)	copy --exclude=/src/api-impl; ninja -C $B libandroid.so.0 libtranslation_layer_main.so android-translation-layer libgxhost.so libOpenSLES.so.1 libvulkan.so.1;;
esac
