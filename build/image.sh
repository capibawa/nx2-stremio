# app image: the layer, and what fetches and prepares Stremio's app on the console (src/start.c), compressed; data on a second, writable image.
# The app itself is only in the image for runs here (app-test.sqfs), in /stremio as stremio-start would leave it.
set -eE -o pipefail
R=/tmp/w/a64/atl; S=/tmp/w/a64/astage; B=/tmp/w/atlb/b; J=usr/lib/java/dex/android_translation_layer; A=/tmp/w/a64/aot; O=$A/tmp/o; F=/tmp/w/noto
rm -rf $S; cp -a $R $S; mkdir -p $S/{root,tmp,dev,proc,sys,run,stremio/lib,stremio/oat/arm64,usr/share/gx}
cp $B/libtranslation_layer_main.so $B/libandroid.so.0 $S/$J/natives/; cp $B/libgxhost.so $S/usr/lib/; cp $B/android-translation-layer /tmp/w/start/stremio-start /tmp/w/art/out/dex2oat $S/usr/bin/
python3 -I /tmp/w/build/image/store.py $S/$J/framework-res.apk $S/res.apk $(unzip -Z1 $S/$J/framework-res.apk | python3 -I /tmp/w/build/image/resskip.py); mv $S/res.apk $S/$J/framework-res.apk
# the app's native libraries are files of their own; the rest of the app is stored (store.py)
python3 -I - /tmp/w/apk/tv.apk $S/stremio/lib <<'P'
import sys,zipfile,os
z=zipfile.ZipFile(sys.argv[1])
for n in z.namelist():
    if n.startswith('lib/arm64-v8a/') and n.endswith('.so') and n.count('/')==2: open(os.path.join(sys.argv[2],os.path.basename(n)),'wb').write(z.read(n))
P
python3 -I /tmp/w/build/image/store.py /tmp/w/apk/tv.apk $S/stremio/stremio-tv.apk lib/
cmp $S/stremio/stremio-tv.apk $A/root/stremio/stremio-tv.apk   # as compiled
cp $A/$J/{api-impl,ghax}.jar $S/$J/; python3 -I /tmp/w/build/image/store.py $B/gstub.jar $S/$J/gstub.jar .depend/
docker run --rm -v /tmp/w/apk:/a:ro atl-build aapt dump badging /a/tv.apk > $S/app
rm $S/usr/lib/java/dex/art/{apachehttp,apache-xml,core-junit,hamcrest,junit-runner}-hostdex.jar   # in libart's list, too, which leaves out what is not there; neither the app nor the layer uses them
# one word in place of ICU's dictionary of Chinese and Japanese (1.5 MB), which only finds where a word ends when text is selected; without a file ICU stops
W=android/icu/impl/data/icudt58b/brkitr/cjdict.dict; mkdir -p $S/dict/$(dirname $W); printf '\xef\xbb\xbf\xe4\xb8\x80\n' > $S/dict/word
docker run --rm -v $S/dict:/o -w /o atl-build gendict --uchars word $W
for j in $S/usr/lib/java/dex/art/*.jar; do
	cmp $j $A/usr/lib/java/dex/art/$(basename $j); mv $j $S/core.jar; [[ $j != *core-libart* ]] || (cd $S/dict; zip -q $S/core.jar $W); unzip -Z1 $S/core.jar | python3 -I /tmp/w/build/image/icudata.py $S/app > $S/skip
	python3 -I /tmp/w/build/image/store.py $S/core.jar $j classes $(cat $S/skip)   # their code is in core.vdex
done; rm -r $S/{core.jar,skip,app,dict}
for d in $J usr/lib/java/dex/art; do mkdir -p $S/$d/oat/arm64; done
cp $O/api-impl.{odex,vdex} $S/$J/oat/arm64/; cp $O/stremio-tv.{odex,vdex} $S/stremio/oat/arm64/; cp $O/core.{odex,vdex} $S/usr/lib/java/dex/art/oat/arm64/
python3 -I /tmp/w/build/image/artpatch.py $R/usr/lib/art/libart.so $S/usr/lib/art/libart.so; cp /tmp/w/art/out/libartcore.so $S/usr/lib/art/   # artcore.cc
python3 -I /tmp/w/build/image/muslpatch.py $S/lib/ld-musl-aarch64.so.1
rm $S/usr/lib/libOpenSLES*; cp $B/libOpenSLES.so.1 $S/usr/lib/
# wolfssl.sh: TLS with the processor's AES and SHA instructions, of its 3283 functions only what Java's side and stremio-start call
D=/tmp/w/a64/atldev; rm $S/usr/lib/libwolfssl.so*
{ echo '{ global:'; llvm-nm -Du --format=just-symbols /tmp/w/wolf/jni/libwolfssljni.so $S/usr/bin/stremio-start | grep -E '^(wolf|wc_)' | sort -u | sed 's/$/;/'; echo 'local: *; };'; } > $S/map
clang --target=aarch64-alpine-linux-musl --sysroot=$D --gcc-toolchain=$D/usr -shared -fuse-ld=lld -Wl,--gc-sections,--version-script=$S/map,-soname,libwolfssl.so.47 -o $S/usr/lib/libwolfssl.so.47 $(find /tmp/w/wolf/arm/{src,wolfcrypt} -name '*.o'); rm $S/map
cp /tmp/w/wolf/jni/libwolfssljni.so $S/usr/lib/java/dex/art/natives/   # wolfssl-java.sh: Java's side of it, which frees a connection only after the last call on it
cp $S/../shim64.so $S/usr/lib/libcshim.so.0; cp $S/../pthread64.so $S/usr/lib/libpthread_bio.so.0; sed -i 's/^libc.so .*/libc.so             libcshim.so.0/' $S/usr/share/bionic_translation/cfg.d/bionic_translation.cfg
bash /tmp/w/build/image/missing.sh
rm -rf $S/usr/lib/lib{EGL,GL,GLESv2}.so* $S/usr/lib/girepository-1.0 $S/usr/lib/gio; python3 -I /tmp/w/build/image/glstub.py $S   # gio: TLS and proxies for GLib's own connections, which nothing makes
printf 'root:x:0:0:root:/root:/bin/sh\n' > $S/etc/passwd; echo 'root:x:0:' > $S/etc/group; echo 'nameserver 10.0.2.3' > $S/etc/resolv.conf; echo 127.0.0.1 localhost > $S/etc/hosts; echo 0123456789abcdef0123456789abcdef > $S/etc/machine-id
cp /tmp/w/image/keymap.xkb $S/usr/share/gx/
cp /tmp/w/icu/icudt*.dat $S/usr/share/icu/*/   # icu.sh: the names of months, languages... in the app's languages
V=$(basename $S/usr/lib/libicuuc.so.??); rm $S/usr/lib/libicu*; cp /tmp/w/icu/libicuuc.so $S/usr/lib/$V; ln -s $V $S/usr/lib/${V/uc/i18n}   # one library under both names
# Android's default font, for other scripts Google's fonts as Android has (fonts.sh), and for what they lack DejaVu, the app's own fallback font and emoji (Alpine's, made smaller)
D=$S/usr/share/fonts; mv $D/dejavu $S/dejavu; rm -rf $D; mkdir $D; cp $F/alpine/Roboto-{Light,Regular,Medium,Bold,Italic,BoldItalic}.ttf $F/use/*.ttf $S/dejavu/DejaVuSans{,-Bold}.ttf $D/; rm -r $S/dejavu
unzip -q -j /tmp/w/apk/tv.apk assets/droid-sans-fallback.ttf -d $D; python3 /tmp/w/build/image/emoji.py $F/alpine/NotoColorEmoji.ttf $D/NotoColorEmoji.ttf
python3 /tmp/w/build/image/symbols.py $D/NotoSansSymbols2-Regular.ttf $D
cp /tmp/w/image/50-android.conf $S/etc/fonts/conf.d/; cp /tmp/w/image/players.conf $S/etc/fonts/; cp /tmp/w/image/fonts.xml $S/usr/share/atl/system/etc/fonts.xml
diff <(grep -oE '[A-Za-z0-9-]+\.ttf' /tmp/w/image/fonts.xml | sort) <(ls $D | sort)   # the list names just the fonts that are there
# where Java looks for its time zones (ANDROID_ROOT is /usr)
mkdir -p $S/usr/usr/share/zoneinfo; python3 -I /tmp/w/build/image/tzdata.py $S/usr/share/zoneinfo $(awk '/^P:/{p=$0} /^V:/ && p=="P:tzdata" {print substr($0,3,5)}' $R/lib/apk/db/installed) $S/usr/usr/share/zoneinfo/tzdata
# fc-cache notes when each folder changed; the image keeps whole seconds only, and with another time every start scanned all fonts
find $D -type d -exec touch -d "$(date '+%F %T')" {} +
rm $S/usr/share/glib-2.0/schemas/org.{gnome.crypto,gtk.Settings,gtk.exampleapp}.*   # settings of programs that are not here
mount --bind /proc $S/proc; trap "umount $S/proc" EXIT
for c in "/usr/bin/fc-cache -s" "/usr/bin/glib-compile-schemas /usr/share/glib-2.0/schemas" "/usr/bin/gdk-pixbuf-query-loaders --update-cache" \
	"/usr/bin/trust extract --overwrite --format=java-cacerts --filter=ca-anchors --purpose server-auth /etc/ssl/certs/java/cacerts"; do HOME=/root chroot $S $c 2>&1 | tail -2; done   # the last: whom Java trusts
umount $S/proc; trap - EXIT; test -s $S/etc/ssl/certs/java/cacerts
# the app's font is not in the image: stremio-start takes it out of the app. fontconfig's cache knows it, and holds as long as the folder's time is the same
t=$(stat -c %Y $D); mkdir $S/stremio/assets; mv $D/droid-sans-fallback.ttf $S/stremio/assets/; ln -s /root/stremio/assets/droid-sans-fallback.ttf $D/; touch -d @$t $D
mkdir -p $S/system/etc/security/cacerts; ln -s /etc/ssl/certs/ca-certificates.crt $S/system/etc/security/cacerts/   # whom VLC trusts
mkdir -p $S/system/fonts; ln -s /usr/share/fonts/droid-sans-fallback.ttf $S/system/fonts/NotoSansCJK-Regular.ttc   # the font that VLC names itself; this one has the same scripts
python3 -I /tmp/w/build/image/gtkvk.py $(realpath $S/usr/lib/libgtk-4.so.1)
# without what only a desktop, a shell or a compiler uses; no program but the layer can be started
find $S/usr/bin $S/usr/sbin $S/bin $S/sbin $S/usr/libexec $S/usr/local -mindepth 1 ! -name android-translation-layer ! -name stremio-start ! -name dex2oat -delete
( cd $S/usr/lib && rm -rf directfb* engines-3 gbm gnome* gtk-* libproxy llvm* ossl-modules pam.d pkcs11 ts vdpau pkgconfig cmake dri security gstreamer-1.0 webkitgtk* )
( cd $S/usr/share && rm -rf $(ls | grep -vxE 'atl|bionic_translation|fontconfig|fonts|glib-2.0|gx|icu|X11|xkeyboard-config-2|zoneinfo') $(ls -d X11/* | grep -v X11/xkb) )   # GTK stops without a keyboard layout
# of the layouts, what GTK's default (evdev, pc105, us) and gx's keyboard (keymap.xkb) are made of: xkbcli compile-keymap --verbose names them
( cd $S/usr/share/xkeyboard-config-2 && find . -type f | grep -vxE '\./(compat/.*|keycodes/(aliases|evdev)|rules/evdev|symbols/(inet|keypad|pc|srvr_ctrl|us)|types/.*)' | xargs rm; find . -type d -empty -delete )
rm $S/usr/lib/art/libart-compiler.so   # dex2oat has the compiler in it (dex2oat.sh)
rm -rf $S/lib/apk $S/usr/lib/apk $S/var/{log,lib,cache/apk} $S/lib/libapk*
find $S/etc -mindepth 1 -maxdepth 1 | grep -vE '/(fonts|ssl|group|hosts|machine-id|passwd|resolv.conf)$' | xargs rm -r; find $S/etc/ssl -mindepth 1 -maxdepth 1 ! -name certs ! -name cert.pem -exec rm -r {} +
python3 -I /tmp/w/build/image/used.py $S --delete | tail -3
# symbols, and the tables for unwinding the stack (1.3 MB of the image) where no C++ exception is caught; those of libart and the layer stay, for a crash's log
find $S/usr/lib $S/lib $S/usr/bin -type f -size +8k | while read f; do case $f in *.odex) continue;; esac; if [ "$(head -c4 $f | tail -c3)" = ELF ]; then llvm-strip --strip-unneeded $f
	[[ $f = */libart.so || $f = */libtranslation_layer_main.so ]] || grep -qE '__cxa_begin_catch|_Unwind_RaiseException' $f || llvm-objcopy --remove-section=.eh_frame --remove-section=.eh_frame_hdr $f; fi; done
sq() { rm -f $2; mksquashfs $1 $2 -comp zstd -Xcompression-level $3 -b 1M -all-root -no-xattrs -quiet -no-progress; }
# the version, which has to be the console program's; which app stremio-start fetches, what dex2oat is told, and what the app has to be compiled for again
mkdir $S/usr/share/stremio; sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' /tmp/w/gxsrc/gx/version.h > $S/usr/share/stremio/version; cp /tmp/w/image/app $S/usr/share/stremio/app; cp /tmp/w/image/compiler $S/usr/share/stremio/compiler
( cd $S && cat $J/{api-impl,ghax}.jar usr/lib/java/dex/art/oat/arm64/core.odex usr/share/stremio/compiler usr/bin/dex2oat | sha256sum | cut -c1-64 ) > $S/usr/share/stremio/layer
cp $S/usr/share/stremio/app $S/stremio/app; cp $S/usr/share/stremio/layer $S/stremio/oat/arm64/layer
P=/tmp/w/a64/app; rm -rf $P; mv $S/stremio $P
[ "${1-}" = test ] || sq $S /tmp/w/gxw/app.sqfs 22   # image.sh test: only the image for runs here
# the same with the test certificate authorities and the core that trusts them (testca.py), for runs here
T=/tmp/w/a64/tstage; rm -rf $T; cp -al $S $T; cp -al $P $T/stremio; cd $T/etc/ssl/certs; rm ca-certificates.crt java/cacerts $T/stremio/lib/libstremio_core_kotlin.so
cat /etc/ssl/certs/ca-certificates.crt /tmp/w/mock/{ca,root}.pem > ca-certificates.crt; cp $S/etc/ssl/certs/java/cacerts java/; chmod u+w java/cacerts; cp /tmp/w/gxw/testcore.so $T/stremio/lib/libstremio_core_kotlin.so
for c in /tmp/w/mock/ca.pem /tmp/w/mock/root.pem; do keytool -importcert -noprompt -alias $(basename $c) -file $c -keystore java/cacerts -storepass changeit 2>/dev/null; done
sq $T /tmp/w/gxw/app-test.sqfs 3
H=/tmp/w/a64/home; rm -rf $H; mkdir -p $H; ln -s /stremio $H/stremio; bash /tmp/w/build/disk.sh /tmp/w/gxw/home.ext4 -d $H   # for runs here, with the test image's app
ls -la /tmp/w/gxw/*.sqfs /tmp/w/gxw/home*.ext4; du -sm $S
