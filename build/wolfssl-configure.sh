# wolfSSL as Alpine's wolfssl-jni, with the processor's instructions; wolfssl-configure.sh OUTDIR [more options]
# session-cache-ref (off by default since 5.9.6): Java keeps wolfSSL_get_session()'s pointer longer than the connection it came from
cd "$(dirname "$0")/.."; TOP=$PWD
S=$TOP/a64/atldev; T="--target=aarch64-alpine-linux-musl --sysroot=$S"; O=$1; shift; mkdir -p $O; cd $O
CC="clang $T" CXX="clang++ $T" AR=llvm-ar RANLIB=llvm-ranlib STRIP=llvm-strip NM=llvm-nm CFLAGS="-O2 -fstack-clash-protection -ffunction-sections -fdata-sections -Wno-error -Qunused-arguments -ffile-prefix-map=$TOP=/tmp/w" LDFLAGS="-fuse-ld=lld -Wl,--as-needed" $TOP/wolf/wolfssl-5.9.6-stable/configure --build=x86_64-linux-gnu --host=aarch64-alpine-linux-musl --prefix=/usr --sysconfdir=/etc --localstatedir=/var \
 --enable-shared --disable-static --enable-reproducible-build --disable-opensslall --disable-opensslextra --enable-aescbc-length-checks --enable-curve25519 --enable-ed25519 --enable-ed25519-stream --disable-oldtls --enable-base64encode --enable-tlsx --enable-scrypt --disable-examples --disable-crypttests --enable-keygen --enable-wolfssh --enable-jni --enable-session-cache-ref "$@"
