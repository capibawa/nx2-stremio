# run.sh: the old libpthread_bio and src/libc/pthread.c, with the same test (Alpine's musl, in the container tools). The old one fails: that is why there is ours
A=/arm64/dev; mkdir -p $A/tmp; cp out/libc/pthread.so /arm64/image/usr/lib/libpthread_bio.so.0 $A/tmp/
bash build/cc64.sh -O2 -Wall -o $A/tmp/test test/libc/t.c || exit 1
for l in libpthread_bio.so.0 pthread.so; do echo "== $l"; timeout 25 chroot $A /tmp/test /tmp/$l $1; result=$?; echo "result $result"; done; exit $result
