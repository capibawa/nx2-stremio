#!/bin/bash
# Changed in December 2026 to run Stremio on the Switch 2.
# Builds gx for an aarch64 Linux host, prepares a sysroot and runs the tests
# (hello, threads, disk, memory, or those named) under qemu-user.
# FFMPEG: a folder with an FFmpeg of one's own (include, lib) to link in place
# of the image's. SHADERS: the folder of the compiled shaders, for programs that
# draw with Vulkan. GX_TRACE=1 traces the guest's syscalls.
set -u

SRC=$(cd "$(dirname "$0")" && pwd)
LKL=${LKL:-/work/linux/tools/lkl}
OUT=${OUT:-/work/gx-out}
CC=aarch64-linux-gnu-gcc
CROSS_LIB=/usr/aarch64-linux-gnu/lib
QEMU=qemu-aarch64-static
SYSROOT=$OUT/sysroot
TESTS=${*:-hello threads disk memory}

mkdir -p "$OUT" "$SYSROOT/lib" "$SYSROOT/bin" || exit 1

echo "== gx"
# Dynamically linked: qemu finds the loader and the libraries in the arm64
# packages of the image.
$CC -O2 -g -Wall -Wextra -Wno-unused-parameter ${GX_1080P:+-DGX_1080P} -DGX_ARENA_SIZE='(256UL << 30)' \
	${SHADERS:+-DGX_VULKAN -Wno-missing-field-initializers -I"$SHADERS" "$SRC"/draw.c "$SRC"/vulkan.c -l:libvulkan.so.1} \
	-I"$LKL/include" ${FFMPEG:+-I"$FFMPEG/include" -L"$FFMPEG/lib"} -I"$SRC" \
	"$SRC"/tramp.S "$SRC"/gmem.c "$SRC"/gmem_low.c "$SRC"/gelf.c "$SRC"/gsys.c "$SRC"/print.c "$SRC"/nat.c "$SRC"/wl.c "$SRC"/video.c "$SRC"/picture.c "$SRC"/pace.c "$SRC"/host_posix.c \
	"$LKL/liblkl.a" -lavcodec ${FFMPEG:+-ldav1d} -lavutil -lpthread -lrt -ldl -lm \
	-o "$OUT/gx" || exit 1

echo "== sysroot"
for lib in ld-linux-aarch64.so.1 libc.so.6 libm.so.6; do
	cp -L "$CROSS_LIB/$lib" "$SYSROOT/lib/$lib" || exit 1
done
for t in $TESTS; do
	$CC -O2 -g -Wall -pthread "$SRC/tests/$t.c" -ldl -o "$SYSROOT/bin/$t" || exit 1
done

# run <name> <pattern the output must contain> <gx arguments...>
run() {
	local name=$1 pattern=$2 log=$OUT/$1.log code
	shift 2
	timeout 120 $QEMU "$OUT/gx" ${GX_TRACE:+-t} "$@" >"$log" 2>&1
	code=$?
	if [ $code -eq 0 ] && grep -q -- "$pattern" "$log" && ! grep -q FAIL "$log"; then
		echo "PASS  $name"
	else
		echo "FAIL  $name (exit $code), see $log:"
		tail -n 40 "$log" | sed 's/^/    /'
		failed=1
	fi
}

echo "== tests"
failed=0
for t in $TESTS; do
	case $t in
	disk)
		# only an image as the root can have a disk at /root
		mkdir -p "$OUT/disk"/{lib,bin,root,dev,proc,sys,tmp} && cp "$SYSROOT"/lib/{ld-linux-aarch64.so.1,libc.so.6} "$OUT/disk/lib/" &&
			cp "$SYSROOT/bin/disk" "$OUT/disk/bin/" && rm -f "$OUT"/disk.{sqfs,ext4} &&
			mksquashfs "$OUT/disk" "$OUT/disk.sqfs" -comp zstd -quiet -no-progress && mke2fs -q -t ext4 -b 4096 "$OUT/disk.ext4" 64M &&
			run $t "^PASS$" -p "$OUT/disk.ext4" "$OUT/disk.sqfs" /bin/disk ;;
	memory)
		# as on the console when it is short of memory; -t for the kernel's side of it: 64 MB went back
		GX_NO_SHARED=1 GX_MEMORY_LOW=1 run $t " 64 MB of data given back" -t "$SYSROOT" /bin/memory ;;
	*)
		run $t "^PASS$" "$SYSROOT" "/bin/$t" ;;
	esac
done
exit $failed
