# copy what the natives need and the image lacks from the ARM64 build system
cd "$(dirname "$0")/../.."; TOP=$PWD
S=$TOP/a64/astage; D=$TOP/a64/atldev
for i in 1 2 3 4; do M=$(LD_LIBRARY_PATH=/usr/lib/java/dex/android_translation_layer/natives:/usr/lib/art:/usr/lib chroot $S /lib/ld-musl-aarch64.so.1 --list /usr/bin/android-translation-layer 2>&1 | sed -n 's/Error loading shared library \([^:]*\):.*/\1/p' | sort -u); [ -z "$M" ] && break; for m in $M; do f=$(find $D/usr/lib -maxdepth 2 -name $m | head -1); [ -n "$f" ] && cp -L $f $S/usr/lib/ && echo "added $m" || echo "missing $m"; done; done
LD_LIBRARY_PATH=/usr/lib/java/dex/android_translation_layer/natives:/usr/lib/art:/usr/lib chroot $S /lib/ld-musl-aarch64.so.1 --list /usr/bin/android-translation-layer 2>&1 | grep Error | head
