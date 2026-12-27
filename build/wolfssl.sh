# wolfssl.sh: TLS, out/wolfssl/: wolfSSL 5.9.6, configured as Alpine's wolfssl-jni (which is at 5.9.4) and built with the processor's instructions (--enable-armasm),
# and Java's side of it, libwolfssljni.so and wolfssljni-hostdex.jar; art_standalone's patch has the changes to them. test/wolfssl.c compares Alpine's library and this one
# session-cache-ref (off by default since 5.9.6): Java keeps wolfSSL_get_session()'s pointer longer than the connection it came from
set -eE -o pipefail; S=$PWD/out/downloads/wolfssl-5.9.6-stable O=out/wolfssl B=/tmp/wolfssl; mkdir -p $O/wolfssl $B; cd $B   # always a new folder: make would keep what another compiler made
[ -e $S/configure ] || (cd $S; ./autogen.sh)
C="--target=aarch64-alpine-linux-musl --sysroot=/arm64/dev"
CC="clang $C" CXX="clang++ $C" LD=ld.lld AR=llvm-ar RANLIB=llvm-ranlib STRIP=llvm-strip NM=llvm-nm LDFLAGS="-fuse-ld=lld -Wl,--as-needed" \
CFLAGS="-O2 -fstack-clash-protection -ffunction-sections -fdata-sections -Wno-error -Qunused-arguments" \
$S/configure --build=x86_64-linux-gnu --host=aarch64-alpine-linux-musl --prefix=/usr --sysconfdir=/etc --localstatedir=/var --enable-armasm \
 --enable-shared --disable-static --enable-reproducible-build --disable-opensslall --disable-opensslextra --enable-aescbc-length-checks --enable-curve25519 --enable-ed25519 --enable-ed25519-stream --disable-oldtls --enable-base64encode --enable-tlsx --enable-scrypt --disable-examples --disable-crypttests --enable-keygen --enable-wolfssh --enable-jni --enable-session-cache-ref
make -j$(nproc) src/libwolfssl.la
cd /w; cp $B/wolfssl/options.h $O/wolfssl/; cp $B/src/.libs/libwolfssl.so.47 $O/
llvm-ar rcD $B/objects.a $(find $B/{src,wolfcrypt} -name '*.o' | sort); cp $B/objects.a $O/   # for the image, which gets only a part (image.sh)
 J=projects/art_standalone; R=$J/external/wolfssljni
D=$(sed -n 's/^LOCAL_CFLAGS:= //p' $R/Android.mk); [ -n "$D" ] || { echo "no flags in $R/Android.mk"; exit 1; }
bash build/cc64.sh $D -Wall -fPIC -shared -Wl,-soname,libwolfssljni.so -Wl,-rpath,'${ORIGIN}' -I$R/native -I$O -I$S -I$J/libnativehelper/include/nativehelper -I$J/libnativehelper/include_jni \
 -o $O/libwolfssljni.so $R/native/*.c -L$O -l:libwolfssl.so.47
export JAVA_HOME=/usr/lib/jvm/java-17-openjdk; javac -nowarn -source 8 -target 8 -bootclasspath out/downloads/android-34.jar -d $B/java $(find $R/src/java -name '*.java' | sort)
dx --dex --output=$O/wolfssljni-hostdex.jar $B/java
ls -la $O/libwolfssljni.so $O/wolfssljni-hostdex.jar
