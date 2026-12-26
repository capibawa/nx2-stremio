# wolfssl.sh: wolfSSL 5.9.6, configured as Alpine's wolfssl-jni (which is at 5.9.4) and built with the processor's instructions (--enable-armasm), into wolf/arm. test/wolfssl.c compares both libraries
cd "$(dirname "$0")/.."; TOP=$PWD
set -e
mkdir -p $TOP/wolf; cd $TOP/wolf; [ -s w.tgz ] || { curl --retry 5 -sSfL -o w.tgz.part https://github.com/wolfSSL/wolfssl/archive/v5.9.6-stable/wolfssl-5.9.6-stable.tar.gz
echo "2791c9efa248b1419c5eea1e3205884b69bb4beadbb5d50bc24a11a5c46316a30371579d6ca3da18e938f091288c615ac05acabaaa4d1a3a0d96d6e0e768db8c  w.tgz.part" | sha512sum -c; mv w.tgz.part w.tgz; }
tar xzf w.tgz; (cd wolfssl-5.9.6-stable; ./autogen.sh); bash ../build/wolfssl-configure.sh $TOP/wolf/arm --enable-armasm; make -C arm -j4 src/libwolfssl.la
