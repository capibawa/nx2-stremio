# run.sh: bionic_translation with Alpine's musl, in the container tools: its loader, its locks, and its setenv(), with which musl's own fails this test
A=/arm64/dev T=/arm64/dev/tmp; mkdir -p $T/app/lib; cp out/bionic/libbionic.so $T/; cc="bash build/cc64.sh -O2 -Wall -Iprojects"
library() { local name=$1; shift; $cc -Wno-builtin-requires-header -Wno-incompatible-library-redeclaration -Wno-tautological-pointer-compare -shared -fPIC -nostdlib -Wl,--allow-shlib-undefined,-z,max-page-size=16384 -o $T/app/lib/$name "$@"; }
set -e; library libfirst.so test/libc/first.c; library libsecond.so test/libc/second.c -L$T/app/lib -lfirst; cp $T/app/lib/libsecond.so $T/; echo 'int not_there(void); int bad(void) { return not_there(); }' | library libbad.so -x c -
$cc -o $T/loader test/libc/loader.c -L$T -lbionic; $cc -o $T/t test/libc/t.c; $cc -o $T/env test/libc/env.c -L$T -Wl,--no-as-needed -lbionic
set +e; run() { echo "== $*"; timeout 25 chroot $A /lib/ld-musl-aarch64.so.1 --library-path /tmp "/tmp/$@"; result=$?; echo "result $result"; bad=$((bad | result)); }
run loader; run t /tmp/libbionic.so; run env; exit $bad
