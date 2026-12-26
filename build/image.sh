# app image: the layer, and what fetches and prepares Stremio's app on the console (src/start.c), compressed; data on a second, writable image.
cd "$(dirname "$0")/.."; TOP=$PWD
set -eE -o pipefail; export SOURCE_DATE_EPOCH=1767225600   # one date for all that is made here, or each image would be another
R=$TOP/a64/atl; S=$TOP/a64/astage; B=$TOP/atlb/b; J=usr/lib/java/dex/android_translation_layer; A=$TOP/a64/aot; O=$A/tmp/o; F=$TOP/noto
rm -rf $S; cp -a $R $S; mkdir -p $S/{root,tmp,dev,proc,sys,run,stremio/lib,usr/share/gx}
cp $B/libtranslation_layer_main.so $B/libandroid.so.0 $S/$J/natives/; cp $B/libgxhost.so $S/usr/lib/; cp $B/android-translation-layer $TOP/start/stremio-start $TOP/art/out/dex2oat $S/usr/bin/
python3 -I $TOP/build/image/store.py $S/$J/framework-res.apk $S/res.apk $(unzip -Z1 $S/$J/framework-res.apk | python3 -I $TOP/build/image/resskip.py); mv $S/res.apk $S/$J/framework-res.apk
# the app's native libraries are files of their own; the rest of the app is stored (store.py)
python3 -I - $TOP/apk/tv.apk $S/stremio/lib <<'P'
import sys,zipfile,os
z=zipfile.ZipFile(sys.argv[1])
for n in z.namelist():
    if n.startswith('lib/arm64-v8a/') and n.endswith('.so') and n.count('/')==2: open(os.path.join(sys.argv[2],os.path.basename(n)),'wb').write(z.read(n))
P
cp $A/$J/{api-impl,ghax}.jar $S/$J/; python3 -I $TOP/build/image/store.py $B/gstub.jar $S/$J/gstub.jar .depend/
docker run --rm -v $TOP/apk:/a:ro atl-build aapt dump badging /a/tv.apk > $S/app
rm $S/usr/lib/java/dex/art/{apachehttp,apache-xml,core-junit,hamcrest,junit-runner}-hostdex.jar   # in libart's list, too, which leaves out what is not there; neither the app nor the layer uses them
# one word in place of ICU's dictionary of Chinese and Japanese (1.5 MB), which only finds where a word ends when text is selected; without a file ICU stops
W=android/icu/impl/data/icudt58b/brkitr/cjdict.dict; mkdir -p $S/dict/$(dirname $W); printf '\xef\xbb\xbf\xe4\xb8\x80\n' > $S/dict/word
docker run --rm -v $S/dict:/o -w /o atl-build gendict --uchars word $W
for j in $S/usr/lib/java/dex/art/*.jar; do
	cmp $j $A/usr/lib/java/dex/art/$(basename $j); mv $j $S/core.jar; [[ $j != *core-libart* ]] || (cd $S/dict; zip -q $S/core.jar $W); unzip -Z1 $S/core.jar | python3 -I $TOP/build/image/icudata.py $S/app > $S/skip
	python3 -I $TOP/build/image/store.py $S/core.jar $j classes $(cat $S/skip)   # their code is in core.vdex
done; rm -r $S/{core.jar,skip,app,dict}
for d in $J usr/lib/java/dex/art; do mkdir -p $S/$d/oat/arm64; done
cp $O/api-impl.{odex,vdex} $S/$J/oat/arm64/; cp $O/core.{odex,vdex} $S/usr/lib/java/dex/art/oat/arm64/
python3 -I $TOP/build/image/artpatch.py $R/usr/lib/art/libart.so $S/usr/lib/art/libart.so; cp $TOP/art/out/libartcore.so $S/usr/lib/art/   # artcore.cc
python3 -I $TOP/build/image/muslpatch.py $S/lib/ld-musl-aarch64.so.1
rm $S/usr/lib/libOpenSLES*; cp $B/libOpenSLES.so.1 $S/usr/lib/
# wolfssl.sh: TLS with the processor's AES and SHA instructions, of its 3283 functions only what Java's side and stremio-start call
D=$TOP/a64/atldev; rm $S/usr/lib/libwolfssl.so*
{ echo '{ global:'; llvm-nm -Du --format=just-symbols $TOP/wolf/jni/libwolfssljni.so $S/usr/bin/stremio-start | grep -E '^(wolf|wc_)' | sort -u | sed 's/$/;/'; echo 'local: *; };'; } > $S/map
clang --target=aarch64-alpine-linux-musl --sysroot=$D --gcc-toolchain=$D/usr -shared -fuse-ld=lld -Wl,--gc-sections,--version-script=$S/map,-soname,libwolfssl.so.47 -o $S/usr/lib/libwolfssl.so.47 $(find $TOP/wolf/arm/{src,wolfcrypt} -name '*.o' | sort); rm $S/map
cp $TOP/wolf/jni/libwolfssljni.so $S/usr/lib/java/dex/art/natives/   # wolfssl-java.sh: Java's side of it, which frees a connection only after the last call on it
cp $S/../shim64.so $S/usr/lib/libcshim.so.0; cp $S/../pthread64.so $S/usr/lib/libpthread_bio.so.0; sed -i 's/^libc.so .*/libc.so             libcshim.so.0/' $S/usr/share/bionic_translation/cfg.d/bionic_translation.cfg
bash $TOP/build/image/missing.sh
rm -rf $S/usr/lib/lib{EGL,GL,GLESv2}.so* $S/usr/lib/girepository-1.0 $S/usr/lib/gio; python3 -I $TOP/build/image/glstub.py $S   # gio: TLS and proxies for GLib's own connections, which nothing makes
printf 'root:x:0:0:root:/root:/bin/sh\n' > $S/etc/passwd; echo 'root:x:0:' > $S/etc/group; echo 'nameserver 10.0.2.3' > $S/etc/resolv.conf; echo 127.0.0.1 localhost > $S/etc/hosts; echo 0123456789abcdef0123456789abcdef > $S/etc/machine-id
cp $TOP/image/keymap.xkb $S/usr/share/gx/
cp $TOP/icu/icudt*.dat $S/usr/share/icu/*/   # icu.sh: the names of months, languages... in the app's languages
V=$(basename $S/usr/lib/libicuuc.so.??); rm $S/usr/lib/libicu*; cp $TOP/icu/libicuuc.so $S/usr/lib/$V; ln -s $V $S/usr/lib/${V/uc/i18n}   # one library under both names
# Android's default font, for other scripts Google's fonts as Android has (fonts.sh), and for what they lack DejaVu, the app's own fallback font and emoji (Alpine's, made smaller)
D=$S/usr/share/fonts; mv $D/dejavu $S/dejavu; rm -rf $D; mkdir $D; cp $F/alpine/Roboto-{Light,Regular,Medium,Bold,Italic,BoldItalic}.ttf $F/use/*.ttf $S/dejavu/DejaVuSans{,-Bold}.ttf $D/; rm -r $S/dejavu
unzip -q -j $TOP/apk/tv.apk assets/droid-sans-fallback.ttf -d $D; python3 $TOP/build/image/emoji.py $F/alpine/NotoColorEmoji.ttf $D/NotoColorEmoji.ttf
python3 $TOP/build/image/symbols.py $D/NotoSansSymbols2-Regular.ttf $D
cp $TOP/image/50-android.conf $S/etc/fonts/conf.d/; cp $TOP/image/players.conf $S/etc/fonts/; cp $TOP/image/fonts.xml $S/usr/share/atl/system/etc/fonts.xml
diff <(grep -oE '[A-Za-z0-9-]+\.ttf' $TOP/image/fonts.xml | sort) <(ls $D | sort)   # the list names just the fonts that are there
# where Java looks for its time zones (ANDROID_ROOT is /usr)
mkdir -p $S/usr/usr/share/zoneinfo; python3 -I $TOP/build/image/tzdata.py $S/usr/share/zoneinfo $(awk '/^P:/{p=$0} /^V:/ && p=="P:tzdata" {print substr($0,3,5)}' $R/lib/apk/db/installed) $S/usr/usr/share/zoneinfo/tzdata
# fc-cache notes when each folder changed; the image keeps whole seconds only, and with another time every start scanned all fonts
find $D -type d -exec touch -d @$SOURCE_DATE_EPOCH {} +
rm $S/usr/share/glib-2.0/schemas/org.{gnome.crypto,gtk.Settings,gtk.exampleapp}.*   # settings of programs that are not here
for c in "/usr/bin/fc-cache -s" "/usr/bin/glib-compile-schemas /usr/share/glib-2.0/schemas" "/usr/bin/gdk-pixbuf-query-loaders --update-cache" \
	"/usr/bin/trust extract --overwrite --format=java-cacerts --filter=ca-anchors --purpose server-auth /etc/ssl/certs/java/cacerts"; do HOME=/root bash $TOP/build/inroot.sh $S $c 2>&1 | tail -2; done   # the last: whom Java trusts
test -s $S/etc/ssl/certs/java/cacerts
# the app's font is not in the image: stremio-start takes it out of the app. fontconfig's cache knows it, and holds as long as the folder's time is the same
t=$(stat -c %Y $D); mkdir $S/stremio/assets; mv $D/droid-sans-fallback.ttf $S/stremio/assets/; ln -s /root/stremio/assets/droid-sans-fallback.ttf $D/; touch -d @$t $D
mkdir -p $S/system/etc/security/cacerts; ln -s /etc/ssl/certs/ca-certificates.crt $S/system/etc/security/cacerts/   # whom VLC trusts
mkdir -p $S/system/fonts; ln -s /usr/share/fonts/droid-sans-fallback.ttf $S/system/fonts/NotoSansCJK-Regular.ttc   # the font that VLC names itself; this one has the same scripts
python3 -I $TOP/build/image/gtkvk.py $(realpath $S/usr/lib/libgtk-4.so.1)
# without what only a desktop, a shell or a compiler uses; no program but the layer can be started
find $S/usr/bin $S/usr/sbin $S/bin $S/sbin $S/usr/libexec $S/usr/local -mindepth 1 ! -name android-translation-layer ! -name stremio-start ! -name dex2oat -delete
( cd $S/usr/lib && rm -rf directfb* engines-3 gbm gnome* gtk-* libproxy llvm* ossl-modules pam.d pkcs11 ts vdpau pkgconfig cmake dri security gstreamer-1.0 webkitgtk* )
( cd $S/usr/share && rm -rf $(ls | grep -vxE 'atl|bionic_translation|fontconfig|fonts|glib-2.0|gx|icu|X11|xkeyboard-config-2|zoneinfo') $(ls -d X11/* | grep -v X11/xkb) )   # GTK stops without a keyboard layout
# of the layouts, what GTK's default (evdev, pc105, us) and gx's keyboard (keymap.xkb) are made of: xkbcli compile-keymap --verbose names them
( cd $S/usr/share/xkeyboard-config-2 && find . -type f | grep -vxE '\./(compat/.*|keycodes/(aliases|evdev)|rules/evdev|symbols/(inet|keypad|pc|srvr_ctrl|us)|types/.*)' | xargs rm; find . -type d -empty -delete )
rm $S/usr/lib/art/libart-compiler.so   # dex2oat has the compiler in it (dex2oat.sh)
rm -rf $S/lib/apk $S/usr/lib/apk $S/var/{log,lib,cache/apk} $S/lib/libapk*
find $S/etc -mindepth 1 -maxdepth 1 | grep -vE '/(fonts|ssl|group|hosts|machine-id|passwd|resolv.conf)$' | xargs rm -r; find $S/etc/ssl -mindepth 1 -maxdepth 1 ! -name certs ! -name cert.pem -exec rm -r {} +
python3 -I $TOP/build/image/used.py $S --delete | tail -3
# symbols, and the tables for unwinding the stack (1.3 MB of the image) where no C++ exception is caught; those of libart and the layer stay, for a crash's log
find $S/usr/lib $S/lib $S/usr/bin -type f -size +8k | while read f; do case $f in *.odex) continue;; esac; if [ "$(head -c4 $f | tail -c3)" = ELF ]; then llvm-strip --strip-unneeded $f
	[[ $f = */libart.so || $f = */libtranslation_layer_main.so ]] || grep -qE '__cxa_begin_catch|_Unwind_RaiseException' $f || llvm-objcopy --remove-section=.eh_frame --remove-section=.eh_frame_hdr $f; fi; done
sq() { rm -f $2; mksquashfs $1 $2 -comp zstd -Xcompression-level $3 -b 1M -all-root -no-xattrs -quiet -no-progress; }
# the version, which has to be the console program's; which app stremio-start fetches, what dex2oat is told, and what the app has to be compiled for again
mkdir $S/usr/share/stremio; sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' $TOP/gxsrc/gx/version.h > $S/usr/share/stremio/version; cp $TOP/image/app $S/usr/share/stremio/app; cp $TOP/image/compiler $S/usr/share/stremio/compiler
( cd $S && cat $J/{api-impl,ghax}.jar usr/lib/java/dex/art/oat/arm64/core.odex usr/share/stremio/compiler usr/bin/dex2oat usr/lib/art/libart.so | sha256sum | cut -c1-64 ) > $S/usr/share/stremio/layer
P=$TOP/a64/app; rm -rf $P; mv $S/stremio $P
sq $S $TOP/nx2-stremio.img 22
