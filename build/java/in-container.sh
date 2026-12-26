# java/in-container.sh: java/build.sh's part inside atl-build
set -e
export JAVA_HOME=/usr/lib/jvm/java-17-openjdk; cp -a /src /tmp/s; cd /tmp/s; [ ! -d /bb/b ] || cp -a /bb/b b; sed -i "s/ -Werror//; s/'--incremental', //" meson.build   # dx --incremental leaves what was there before in the file
[ -d b ] || meson setup b --prefix=/usr -Dasm_jar_path=/bb/jars/asm-9.7.jar -Dasm_tree_jar_path=/bb/jars/asm-tree-9.7.jar -Dgetopt_jar_path=/bb/jars/java-getopt-1.0.13.jar
# not the C code: layer.py builds that, for ARM64. framework-res.apk first: aapt writes R.java beside it, which meson.build does not say, and the Java would be compiled with half of it
code=$(grep -oE '^build [^:]+\.[ch]:' b/build.ninja | sed 's/^build //; s/:$//')
{ ninja -C b res/framework-res/framework-res.apk && ninja -C b api-impl.jar ghax.jar gstub.jar $code; } > /tmp/nj 2>&1 || { grep -aA3 "error:" /tmp/nj; tail -15 /tmp/nj; exit 1; }
rm -rf /bb/b /bb/h; cp -a src/api-impl-jni/generated_headers /bb/h; cp -a b /bb/b
