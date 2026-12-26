# the old libpthread_bio and src/libc/pthread.c, with the same test (Alpine's musl, qemu)
cd "$(dirname "$0")/../.."; A=a64/atldev; cp a64/pthread64.so $A/tmp/; cp a64/atl/usr/lib/libpthread_bio.so.0 $A/tmp/old.so
bash build/cc64.sh -O2 -Wall -o $A/tmp/biot test/libc/t.c || exit 1
for l in old.so pthread64.so; do echo "== $l"; timeout 25 chroot $A /tmp/biot /tmp/$l $1; echo "result $?"; done
