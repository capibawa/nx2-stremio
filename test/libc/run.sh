# run.sh: what src/libc/ has in place of another library's, with the same test for both (Alpine's musl, in the container tools): the old libpthread_bio and pthread.c,
# musl's setenv() and the one in shim.c. The old ones fail: that is why there is ours
A=/arm64/dev; mkdir -p $A/tmp; cp out/libc/pthread.so /arm64/image/usr/lib/libpthread_bio.so.0 $A/tmp/
bash build/cc64.sh -O2 -Wall -o $A/tmp/test test/libc/t.c || exit 1
for l in libpthread_bio.so.0 pthread.so; do echo "== $l"; timeout 25 chroot $A /tmp/test /tmp/$l $1; result=$?; echo "result $result"; done
cp out/libc/shim.so /arm64/image/usr/lib/libc_bio.so.0 $A/tmp/; bash build/cc64.sh -O2 -Wall -o $A/tmp/env test/libc/env.c || exit 1
for l in "" "--preload /tmp/shim.so"; do echo "== setenv ${l:-musl}"; timeout 25 chroot $A /lib/ld-musl-aarch64.so.1 --library-path /tmp $l /tmp/env; env=$?; echo "result $env"; done; exit $((result || env))
