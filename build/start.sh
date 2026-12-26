# start.sh: the first program in the image (src/start.c), which fetches Stremio's app: out/start/stremio-start. TLS is the image's (wolfssl.sh)
set -e; O=out/start W=out/wolfssl; mkdir -p $O; C="bash build/cc64.sh -O2 -fPIE -Wall -Wextra -Iprojects/chromium-nx/gx"
$C -c -o $O/gxhost.o projects/chromium-nx/gx/guest/gxhost.c
$C -Wno-missing-field-initializers -Wno-format-truncation -I$W -Iout/downloads/wolfssl-5.9.6-stable -pie -Wl,--gc-sections,--as-needed,-s -o $O/stremio-start src/start.c $O/gxhost.o -L$W -l:libwolfssl.so.47 -lz
ls -la $O/stremio-start
