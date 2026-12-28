# start.sh: out/start/: stremio-start, the first program in the image (src/start.c), which fetches Stremio's app; and the image's libwolfssl.so.47
# (wolfssl.sh): of its 3283 functions only what this program and Java's side of it call
set -eE -o pipefail; O=out/start W=out/wolfssl; mkdir -p $O; C="bash build/cc64.sh -O2 -fPIE -Wall -Wextra -Iprojects/chromium-nx/gx"
$C -c -o $O/gxhost.o projects/chromium-nx/gx/guest/gxhost.c
$C -Wno-missing-field-initializers -Wno-format-truncation -I$W -Iout/downloads/wolfssl-5.9.6-stable -pie -Wl,--gc-sections,--as-needed,-s -o $O/stremio-start src/start.c $O/gxhost.o -L$W -l:libwolfssl.so.47 -lz
{ echo '{ global:'; llvm-nm -Du --format=just-symbols $W/libwolfssljni.so $O/stremio-start | grep -E '^(wolf|wc_)' | sort -u | sed 's/$/;/'; echo 'local: *; };'; } > $O/map
bash build/cc64.sh -shared -Wl,--gc-sections,--version-script=$O/map,-soname,libwolfssl.so.47 -o $O/libwolfssl.so.47 -Wl,--whole-archive $W/objects.a -Wl,--no-whole-archive
ls -la $O
