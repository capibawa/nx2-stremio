# start.sh: the first program in the image (src/start.c), which fetches Stremio's app, for arm64 into start/stremio-start. TLS is the image's (wolfssl.sh).
cd "$(dirname "$0")/.."; TOP=$PWD
W=$TOP/wolf; O=$TOP/start/out; rm -rf $O; mkdir -p $O; cd $TOP/start
C="bash $TOP/build/cc64.sh -O2 -fPIE -Wall -Wextra -I$TOP/gxsrc/gx"
$C -c -o $O/gxhost.o $TOP/gxsrc/gx/guest/gxhost.c &&
$C -Wno-missing-field-initializers -Wno-format-truncation -I$W/arm -I$W/wolfssl-5.9.6-stable -pie -Wl,--gc-sections,--as-needed,-s -o stremio-start $TOP/src/start.c $O/gxhost.o -L$W/arm/src/.libs -l:libwolfssl.so.47 -lz && ls -la stremio-start
