# compile.sh core|layer|app: Java compiled ahead of time for the console, into out/java/  (layer and app again whenever api-impl.jar changes)
# The app is compiled here only for runs on the PC; the console does it itself, with the same options (image/compiler).
# The layer and the app are stored, not compressed (store.py): their compiled files then need no copy of the dex code.
# The runtime allows that only for files of one jar, so the core library's has one (and its jars none, image.sh).
set -eE -o pipefail; O=$PWD/out/java; mkdir -p $O
# in the container's copy of Alpine's packages for the console, which is gone with the container
A=/arm64/image; D=$A/usr/lib/java/dex/android_translation_layer; L=/usr/lib/art/../java/dex/android_translation_layer; Y="--no-generate-debug-info --copy-dex-files=false"
mkdir -p $A/{tmp/o,proc,dev}; chroot $A /bin/busybox --install -s; cp build/compile/* $A/tmp/; cp out/art/dex2oat $A/tmp/d2o; cp out/wolfssl/wolfssljni-hostdex.jar $A/usr/lib/java/dex/art/
J=$A/usr/lib/java/dex/art/core-oj-hostdex.jar; [ $1 != core ] || bash build/corejava.sh $J $O/core-oj-hostdex.jar; cp $O/core-oj-hostdex.jar $J
python3 -I build/image/artpatch.py $A/usr/lib/art/libart.so $A/usr/lib/art/libart.so   # the compiler uses it, as on the console
case $1 in
core) X="--no-generate-debug-info" bash build/inroot.sh $A /bin/sh /tmp/core.sh;;
layer) for j in api-impl ghax; do python3 -I build/image/store.py out/layer/b/$j.jar $O/$j.jar .depend/; cp $O/$j.jar $D/; done
	X="$Y" bash build/inroot.sh $A /bin/sh /tmp/app.sh $L/api-impl.jar /tmp/o/api-impl.odex 'PCL[]';;
app) cp $O/{api-impl,ghax}.jar $D/; mkdir -p $A/root/stremio; python3 -I build/image/store.py out/downloads/stremio.apk $O/stremio-tv.apk lib/; cp $O/stremio-tv.apk $A/root/stremio/
	mapfile -t options < image/compiler; bash build/inroot.sh $A /usr/bin/env LD_LIBRARY_PATH=/usr/lib/art /tmp/d2o "${options[@]}" -j4 --oat-file=/tmp/o/stremio-tv.odex;;
esac
ls -la $A/tmp/o; cp $A/tmp/o/* $O/
