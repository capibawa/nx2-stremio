# barriers.sh LINUX VIRTIO_C: what LKL lacks for devices on other cores than the kernel's.
# Both kernel builds run it.
set -eu
SRC=$(cd "$(dirname "$0")" && pwd)
# The kernel's side. Its makefiles only notice the generic header, which every
# object names: a new one of our own does not rebuild what used the generated one.
if ! cmp -s "$SRC/barrier.h" "$1/arch/lkl/include/asm/barrier.h"; then
	cp "$SRC/barrier.h" "$1/arch/lkl/include/asm/barrier.h"
	touch "$1/include/asm-generic/barrier.h"
	rm -f "$1/tools/lkl/lib/lkl.o"
fi
# The device's side: each writes an index, then looks whether the other side
# has moved on. Without a barrier between, both can miss it, and the queue waits.
grep -q '/\* before used_event' "$2" ||
sed -i -e 's/^\tq->used->idx = htole16(idx);$/&\n\t__sync_synchronize();   \/* before used_event is read *\//' \
	-e 's/^\t\*((uint16_t \*)&q->used->ring\[q->num\]) = val;$/&\n\t__sync_synchronize();   \/* before avail->idx is read again *\//' "$2"
[ "$(grep -c '__sync_synchronize();   /\* before' "$2")" = 2 ] || { echo "virtio.c has changed: no barriers put in"; exit 1; }
