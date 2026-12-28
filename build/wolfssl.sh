# wolfssl.sh: TLS, out/wolfssl/: wolfSSL 5.9.6, configured as Alpine's wolfssl-jni (which is at 5.9.4) and built with the processor's instructions (--enable-armasm),
# and the C code of Java's side of it, libwolfssljni.so (the Java code: corejava.sh). test/wolfssl.c compares Alpine's library and this one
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
llvm-ar rcD $B/objects.a $(find $B/{src,wolfcrypt} -name '*.o' | sort); cp $B/objects.a $O/   # for the image, which gets only a part (start.sh)
J=projects/art_standalone; R=$J/external/wolfssljni
D='-D__ANDROID__ -DHAVE_FFDHE_2048 -DWOLFSSL_TLS13 -DHAVE_TLS_EXTENSIONS -DHAVE_SUPPORTED_CURVES -DTFM_TIMING_RESISTANT -DECC_TIMING_RESISTANT -DWC_RSA_BLINDING -DHAVE_AESGCM -DWOLFSSL_SHA512 -DWOLFSSL_SHA384 -DHAVE_HKDF -DNO_DSA -DHAVE_ECC -DTFM_ECC256 -DECC_SHAMIR -DWC_RSA_PSS -DWOLFSSL_BASE64_ENCODE -DNO_RC4 -DWOLFSSL_SHA224 -DWOLFSSL_SHA3 -DHAVE_POLY1305 -DHAVE_ONE_TIME_AUTH -DHAVE_CHACHA -DHAVE_HASHDRBG -DHAVE_TLS_EXTENSIONS -DHAVE_SUPPORTED_CURVES -DHAVE_EXTENDED_MASTER -DHAVE_SNI -DHAVE_ALPN -DWOLFSSL_JNI -DWOLFSSL_DTLS -DOPENSSL_EXTRA -DOPENSSL_ALL -DHAVE_EX_DATA -DHAVE_CRL -DHAVE_OCSP -DHAVE_CRL_MONITOR -DPERSIST_SESSION_CACHE -DPERSIST_CERT_CACHE -DATOMIC_USER -DHAVE_PK_CALLBACKS -DWOLFSSL_CERT_EXT -DWOLFSSL_CERT_GEN -DHAVE_ENCRYPT_THEN_MAC -DNO_MD4 -DWOLFSSL_ENCRYPTED_KEYS -DNO_DES3 -DKEEP_PEER_CERT -DSESSION_CERTS -DHAVE_SESSION_TICKET -DSIZEOF_LONG=4 -DSIZEOF_LONG_LONG=8 -Os -fomit-frame-pointer'
bash build/cc64.sh $D -Wall -fPIC -shared -Wl,-soname,libwolfssljni.so -Wl,-rpath,'${ORIGIN}' -I$R/native -I$O -I$S -I$J/libnativehelper/include/nativehelper -I$J/libnativehelper/include_jni \
 -o $O/libwolfssljni.so $R/native/*.c -L$O -l:libwolfssl.so.47
ls -la $O/libwolfssljni.so
