# copy what the image's programs and native libraries need and it lacks from the ARM64 build system; fails if the console's loader still does not find everything
S=out/image; D=/arm64/dev; L=/usr/lib/java/dex/android_translation_layer/natives:/usr/lib/art:/usr/lib
errors() { for f in /usr/bin/{android-translation-layer,dex2oat} $(cd $S; printf '/%s ' usr/lib/java/dex/art/natives/*); do
	LD_LIBRARY_PATH=$L chroot $S /lib/ld-musl-aarch64.so.1 --preload /usr/lib/art/libart.so --list $f 2>&1; done | grep ^Error | sort -u; }
for i in 1 2 3 4; do for m in $(errors | sed -n 's/Error loading shared library \([^:]*\):.*/\1/p' | sort -u); do
	f=$(find $D/usr/lib -maxdepth 2 -name $m | head -1); [ -z "$f" ] || { cp -L $f $S/usr/lib/; echo "added $m"; }; done; done
[ -z "$(errors | tee /dev/stderr)" ]
