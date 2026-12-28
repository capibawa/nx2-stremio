# image.sh: out/nx2-stremio.img, the console's system: the folder image/ as it is, what other steps have made, and of Alpine's packages (/arm64/image) the files
# named here and the libraries that all these need (libraries.py). In out/app/: what stremio-start (src/start.c) takes out of Stremio's app on the console
set -eE -o pipefail; export SOURCE_DATE_EPOCH=1767225600   # one date for all that is made here, or each image would be another
A=/arm64/image S=out/image P=out/app B=out/layer/b JAVA=out/image/usr/lib/java/dex; LAYER=$JAVA/android_translation_layer; ART=$JAVA/art
rm -rf $S $P; cp -a image $S; mkdir -p $S/{root,tmp,dev,proc,sys,run,usr/{bin,lib/art},etc/ssl/certs/java,var/cache} {$LAYER,$ART}/{natives,oat/arm64} $P/{lib,assets}
store() { python3 -I build/image/store.py "$@"; }

# the app's native libraries; the rest of it is stored (compile.sh)
unzip -q -j out/downloads/stremio.apk 'lib/arm64-v8a/*.so' -d $P/lib
# programs
cp $B/android-translation-layer out/start/stremio-start out/art/dex2oat $S/usr/bin/
# the Android layer
cp $B/libtranslation_layer_main.so $B/libandroid.so.0 $LAYER/natives/; cp $B/libgxhost.so $B/libOpenSLES.so.1 $S/usr/lib/
cp out/java/{api-impl,ghax}.jar $LAYER/; cp out/java/api-impl.{odex,vdex} $LAYER/oat/arm64/
store $B/res/framework-res/framework-res.apk $LAYER/framework-res.apk; store $B/gstub.jar $LAYER/gstub.jar .depend/
# Java. The core library's code is in core.vdex
cp out/art/lib{art,androidfw}.so $S/usr/lib/art/; cp out/art/lib{javacore,openjdk}.so out/wolfssl/libwolfssljni.so $ART/natives/; cp out/java/core.{odex,vdex} $ART/oat/arm64/
K=out/corejava/core.jar; store $K $ART/core.jar classes $(unzip -Z1 $K | python3 -I build/image/icudata.py <(aapt dump badging out/downloads/stremio.apk))
# C libraries. ICU's is one library under two names
cp out/start/libwolfssl.so.47 $S/usr/lib/; cp out/libc/shim.so $S/usr/lib/libcshim.so.0; cp out/libc/pthread.so $S/usr/lib/libpthread_bio.so.0
V=$(basename $A/usr/lib/libicuuc.so.??); cp out/icu/libicuuc.so $S/usr/lib/$V; ln -s $V $S/usr/lib/${V/uc/i18n}
# Alpine's: the C library, which is the loader, too; how fonts are chosen; whom TLS trusts; time zones; the settings that GTK asks for; its keyboard layout, without which it stops, and what
# gx's (keymap.xkb) is made of: xkbcli compile-keymap --verbose names them
mapfile -t files < <(cd $A; ls -d lib/ld-musl-aarch64.so.1 etc/fonts etc/ssl/{cert.pem,certs/ca-certificates.crt} usr/share/{fontconfig/conf.avail,zoneinfo,glib-2.0/schemas/org.{gnome.{desktop,system},gtk.gtk4}.*} \
	usr/share/xkeyboard-config-2 usr/share/X11/xkb/{compat,types,keycodes/{aliases,evdev},rules/evdev,symbols/{inet,keypad,pc,srvr_ctrl,us}})
(cd $A; cp -a --parents "${files[@]}" $OLDPWD/$S/)
python3 -I build/image/muslpatch.py $S/lib/ld-musl-aarch64.so.1
# ICU's data (icu.sh): the names of months, languages... in the app's languages
D=$(cd $A; echo usr/share/icu/*); mkdir -p $S/$D; cp out/icu/icudt*.dat $S/$D/
python3 -I build/image/libraries.py $S $P
python3 -I build/image/gtkvk.py $S/usr/lib/libgtk-4.so.1

# what Alpine's programs make of the image's files
alpine() { $A/lib/ld-musl-aarch64.so.1 --library-path $A/lib:$A/usr/lib $A/usr/bin/"$@"; }
alpine glib-compile-schemas $S/usr/share/glib-2.0/schemas
mkdir -p $A/{proc,dev}; bash build/inroot.sh $A /usr/bin/trust extract --format=java-cacerts --filter=ca-anchors --purpose server-auth /cacerts; cp $A/cacerts $S/etc/ssl/certs/java/   # whom Java trusts
# fontconfig's cache holds as long as the folder's time is the one that it notes; the image keeps whole seconds only. The app's font is not in the image: stremio-start
# takes it out of the app. The cache knows it
F=$S/usr/share/fonts; cp -r out/fonts $F; touch -d @$SOURCE_DATE_EPOCH $F; alpine fc-cache -s -y $PWD/$S
mv $F/droid-sans-fallback.ttf $P/assets/; ln -s /root/stremio/assets/droid-sans-fallback.ttf $F/; touch -d @$SOURCE_DATE_EPOCH $F

# without symbols, and without the tables for unwinding the stack (1.3 MB of the image) where no C++ exception is caught (a crash's log goes by the frame pointers)
find $S/usr/{lib,bin} $S/lib -type f -size +8k ! -name '*.odex' | while read -r f; do [ "$(head -c4 $f | tail -c3)" = ELF ] || continue
	llvm-strip --strip-unneeded $f; grep -qE '__cxa_begin_catch|_Unwind_RaiseException' $f || llvm-objcopy --remove-section=.eh_frame --remove-section=.eh_frame_hdr $f; done
# the console's loader has to find every library and every name in it
L=/usr/lib/java/dex/android_translation_layer/natives:/usr/lib/art:/usr/lib
for f in $S/usr/bin/* $ART/natives/*; do chroot $S /lib/ld-musl-aarch64.so.1 --library-path $L --preload /usr/lib/art/libart.so --list ${f#$S}; done > out/log/image.loaded 2>&1 || true
! grep ^Error out/log/image.loaded
# the version, which has to be the console program's, and what the app has to be compiled for again
sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' projects/chromium-nx/gx/version.h > $S/usr/share/stremio/version
cat $LAYER/{api-impl,ghax}.jar $ART/oat/arm64/core.odex $S/usr/share/stremio/compiler $S/usr/bin/dex2oat $S/usr/lib/art/libart.so | sha256sum | cut -c1-64 > $S/usr/share/stremio/layer
rm -f out/nx2-stremio.img; mksquashfs $S out/nx2-stremio.img -comp zstd -Xcompression-level 22 -b 1M -all-root -no-xattrs -quiet -no-progress
