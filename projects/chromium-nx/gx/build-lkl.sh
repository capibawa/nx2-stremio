#!/bin/bash
# Changed in December 2026 to run Stremio on the Switch 2.
# Rebuilds the LKL kernel gx links against, with the options of gx/lkl/config.
#
#   docker exec lkl-gx bash /project/gx/build-lkl.sh
set -eu

LINUX=${LINUX:-/work/linux}
SRC=$(cd "$(dirname "$0")" && pwd)
CROSS=aarch64-linux-gnu-

cd "$LINUX"
# The console's disk device (gx/lkl/virtio_blk.c says why), here too.
cp "$SRC/lkl/virtio_blk.c" tools/lkl/lib/virtio_blk.c
git checkout -q tools/lkl/lib/virtio.c
cat "$SRC/lkl/virtio-defer.c" >>tools/lkl/lib/virtio.c
bash "$SRC/lkl/barriers.sh" . tools/lkl/lib/virtio.c
sed -i "s/^#define VIRTIO_REQ_MAX_BUFS.*/#define VIRTIO_REQ_MAX_BUFS 130/" tools/lkl/lib/virtio.h
bash "$SRC/lkl/config.sh" . $CROSS "$SRC/lkl/config"
make -C tools/lkl KCONFIG=gx_defconfig CROSS_COMPILE=$CROSS -j"$(nproc)" >/tmp/lkl-build.log 2>&1 ||
	{ tail -n 40 /tmp/lkl-build.log; exit 1; }
ls -la tools/lkl/liblkl.a
