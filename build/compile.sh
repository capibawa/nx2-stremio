# compile ahead of time for the console: compile.sh core|layer|app  (layer and app again whenever api-impl.jar changes)
# The app is compiled here only for runs on the PC; the console does it itself, with the same options (compiler).
# The layer and the app are stored, not compressed (store.py): their compiled files then need no copy of the dex code.
# The runtime allows that only for files of one jar, so the core library's has one (and its jars none, image.sh).
cd "$(dirname "$0")/.."; TOP=$PWD
A=$TOP/a64/aot; D=$A/usr/lib/java/dex/android_translation_layer; L=/usr/lib/art/../java/dex/android_translation_layer
Y="--no-generate-debug-info --copy-dex-files=false"
mkdir -p $A/tmp/o; cp $TOP/build/compile/* $A/tmp/
for w in "$@"; do case $w in
 core) python3 -I $TOP/build/image/artpatch.py $TOP/a64/atl/usr/lib/art/libart.so $A/usr/lib/art/libart.so || exit 1   # the compiler uses it, as on the console
  X="--no-generate-debug-info" bash $TOP/build/inroot.sh $A /bin/sh /tmp/core.sh;;
 layer) for j in api-impl ghax; do rm -f $D/$j.jar; python3 -I $TOP/build/image/store.py $TOP/atlb/b/$j.jar $D/$j.jar .depend/ || exit 1; done
  X="$Y" bash $TOP/build/inroot.sh $A /bin/sh /tmp/app.sh $L/api-impl.jar /tmp/o/api-impl.odex 'PCL[]';;
 app) mkdir -p $A/root/stremio; python3 -I $TOP/build/image/store.py $TOP/apk/tv.apk $A/root/stremio/stremio-tv.apk lib/
  mapfile -t O < $TOP/image/compiler
  bash $TOP/build/inroot.sh $A /usr/bin/env LD_LIBRARY_PATH=/usr/lib/art /tmp/d2o "${O[@]}" -j4 --oat-file=/tmp/o/stremio-tv.odex && ls -la $A/tmp/o/stremio-tv.*;;
esac; done
