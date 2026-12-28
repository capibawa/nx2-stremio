#!/bin/bash
# Changed in December 2026 to run Stremio on the Switch 2.
# Builds gx for the Nintendo Switch: nx2-stremio.nro, in /work/gx-nx.
# ICON (a JPEG of 256 x 256) is the program's.
#
#   docker exec lkl-gx-nx bash /project/gx/build-nx.sh
#
# The container is devkitpro/devkita64 with the kernel's build tools, this
# repository on /project and the "lklwork" volume on /work:
#   docker run -d --name lkl-gx-nx -v <repository>:/project -v lklwork:/work \
#       devkitpro/devkita64:latest sleep infinity
#   docker exec lkl-gx-nx apt-get install -y flex bison bc libelf-dev cpio rsync build-essential
#
# SWITCH2=1 builds for the Switch 2 instead, with libounce (libnx for the
# Switch 2) and OunceVK (its EGL and GLES) from ounce-devkit
# (https://github.com/ouncebrew/ounce-devkit), in a container made from that
# repository's Dockerfile:
#   docker run -d --name cnx-nx2 -v <repository>:/project -v cnxwork:/work \
#       ounce-devkit sleep infinity
#   docker exec cnx-nx2 apt-get install -y flex bison bc libelf-dev cpio rsync build-essential python3
#   docker exec -e SWITCH2=1 cnx-nx2 bash /project/gx/build-nx.sh
# Its kernel and objects are apart: /work/linux-nx2 and /work/gx-nx2.
#
# FFMPEG: a folder with an FFmpeg of one's own (include, lib) to link in place
# of the portlibs'.
# EMPTY_DISK: the disk for the app's data at the first start, as a gzip file.
# START_FONT_MEDIUM, START_FONT_REGULAR: the start screen's, TrueType files.
# GX_VERSION: another version than version.h's, for a test of update.c.
set -eu

export DEVKITPRO=/opt/devkitpro
export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH

SWITCH2=${SWITCH2:-}
if [ -n "$SWITCH2" ]; then
	[ -e "$DEVKITPRO/libounce/switch2_cpu.mk" ] ||
		{ echo "SWITCH2=1 needs ounce-devkit (libounce) in $DEVKITPRO"; exit 1; }
	SFX=2
else
	SFX=
fi

SRC=$(cd "$(dirname "$0")" && pwd)
LINUX=${LINUX:-/work/linux-nx$SFX}
LKL=$LINUX/tools/lkl
OUT=${OUT:-/work/gx-nx$SFX}
CROSS=aarch64-none-elf-

mkdir -p "$OUT/obj" "$OUT/lkl"

echo "== kernel"
if [ ! -d "$LINUX" ]; then
	git -C /work/linux worktree prune
	git -C /work/linux worktree add -q --detach "$LINUX" HEAD
fi
# hostfs, UML's filesystem of the host's files, made to build in LKL: the
# browser's profile and downloads are folders of the SD card (gx/hostfs_nx.c
# is the other half).
if ! grep -q "^config HOSTFS" "$LINUX/arch/lkl/Kconfig"; then
	printf '\nconfig HOSTFS\n\tbool "Host filesystem (gx)"\n\tdefault y\n' >>"$LINUX/arch/lkl/Kconfig"
	rm -f "$LKL/lib/lkl.o" "$LINUX/.config"
fi
for f in Makefile os.h init.h kern.h hostfs_lkl.c; do
	if ! cmp -s "$SRC/lkl/hostfs/$f" "$LINUX/fs/hostfs/$f"; then
		cp "$SRC/lkl/hostfs/$f" "$LINUX/fs/hostfs/$f"
		rm -f "$LKL/lib/lkl.o"
	fi
done
bash "$SRC/lkl/barriers.sh" "$LINUX" "$LKL/lib/virtio.c"
# UML's hostfs forgets every name as soon as it is unused, so that what the
# host changes behind it is seen: each lookup went to the card (3000 a page
# load). Nothing else writes these folders here: names are kept.
if grep -q "sb->s_d_op = &simple_dentry_operations;" "$LINUX/fs/hostfs/hostfs_kern.c"; then
	sed -i 's|\tsb->s_d_op = &simple_dentry_operations;|\t/* gx: names kept (build-nx.sh) */|' \
		"$LINUX/fs/hostfs/hostfs_kern.c"
	rm -f "$LKL/lib/lkl.o"
fi
bash "$SRC/lkl/config.sh" "$LINUX" $CROSS "$SRC/lkl/config" "$SRC/lkl/config-nx"
if [ ! -e "$LKL/lib/lkl.o" ]; then
	make -C "$LKL" KCONFIG=gx_defconfig CROSS_COMPILE=$CROSS -j"$(nproc)" "$LKL/lib/lkl.o" >"$OUT/kernel.log" 2>&1 ||
		{ tail -n 40 "$OUT/kernel.log"; exit 1; }
fi
if [ ! -e "$OUT/lkl-nro.o" ] || [ "$LKL/lib/lkl.o" -nt "$OUT/lkl-nro.o" ]; then
	# Without debug information, and with .rodata writable: the kernel's
	# holds pointers that are relocated when the NRO is loaded, and the
	# loader maps read-only data before it relocates (scripts/build-nro.sh).
	${CROSS}objcopy --strip-debug "$LKL/lib/lkl.o" "$OUT/lkl-stripped.o"
	${CROSS}objcopy --set-section-flags .rodata=alloc,load,contents,data \
		--rename-section .rodata=.kernel.rodata "$OUT/lkl-stripped.o" "$OUT/lkl-nro.o"
	rm "$OUT/lkl-stripped.o"
fi

# LKL's headers, and the parts of its host library that are not POSIX.
rm -rf "$OUT/include"
cp -r "$LKL/include" "$OUT/include"
printf '#define LKL_HOST_CONFIG_AARCH64 y\n#define LKL_HOST_CONFIG_VIRTIO_NET y\n#define LKL_HOST_CONFIG_VIRTIO_BLK y\n' \
	>"$OUT/include/lkl_autoconf.h"
cp "$LKL"/lib/{iomem.c,iomem.h,jmp_buf.c,jmp_buf.h,utils.c,virtio.c,virtio.h,virtio_net.c,virtio_blk.c,net.c,fs.c,endian.h} \
	"$OUT/lkl/"
# The disk's requests on threads of their own rather than under the kernel's
# processor (gx/lkl/virtio-defer.c says why): LKL's virtio_blk.c is replaced,
# and what it needs is added to virtio.c.
cp "$SRC/lkl/virtio_blk.c" "$OUT/lkl/virtio_blk.c"
cat "$SRC/lkl/virtio-defer.c" >>"$OUT/lkl/virtio.c"
sed -i "s/^#define VIRTIO_REQ_MAX_BUFS.*/#define VIRTIO_REQ_MAX_BUFS 130/" "$OUT/lkl/virtio.h"

# The EGL and GLES functions the guest can reach: those of its thunk libraries
# (build-pc.sh makes them from the same headers) that Mesa for the Switch has.
thunks() { grep -ohE "$1 [a-zA-Z0-9]+" "${@:2}" | awk '{ print $2 }'; }
PORTLIBS=$DEVKITPRO/portlibs/switch
# The Switch 2's: OunceVK's EGL and GLES, in portlibs/switch2, in place of
# Mesa's; the rest of the portlibs (FFmpeg, curl, FreeType...) are the
# Switch's, which need only the C library and libnx (libounce here).
if [ -n "$SWITCH2" ]; then
	LIBNX=$DEVKITPRO/libounce
	GLLIBS=$DEVKITPRO/portlibs/switch2
	CPU=$(sed -n 's/^SWITCH2_CPU[[:space:]]*:=[[:space:]]*//p' "$LIBNX/switch2_cpu.mk")
	PLATFORM="-D__SWITCH__ -D__SWITCH2__ -I$GLLIBS/include"
	GL_LINK="-lEGL -lGLESv2 -lglapi"
	# Its libEGL.a is a linker script for libouncevk-gl.a, which has them all.
	GL_NM="$GLLIBS/lib/libouncevk-gl.a"
	# libounce_core, not libounce (-lnx): libounce's start hands the whole
	# heap to its own allocator (mimalloc) and leaves fake_heap_start at
	# fake_heap_end, and the guest's pool, carved out of that heap by
	# host_reserve() (host_nx.c), found nothing. libounce_core keeps
	# newlib's malloc, the one gx is written for.
	# And threads started without a stack size get more than libounce's
	# 128 KB (host_nx.c, __wrap___syscall_thread_create).
	VIDEO="$SRC/video_nx2.c $SRC/rgb10.c"
	NX_LINK="-lounce_core -Wl,--wrap=__syscall_thread_create"
	# The ends on purpose (abort, assert, diagAbortWithResult, exit) say who
	# called them in the log first (host_nx.c, say_who_ends()).
	NX_LINK="$NX_LINK -Wl,--wrap=abort -Wl,--wrap=__assert_func -Wl,--wrap=diagAbortWithResult -Wl,--wrap=exit"
	for f in svcBreak svcExitProcess svcArbitrateLock svcArbitrateUnlock; do
		NX_LINK="$NX_LINK -Wl,--wrap=$f"
	done
	# Each thread ends at its next wait when the program is over (host_nx.c,
	# end_if_over()).
	for f in svcCreateThread svcWaitProcessWideKeyAtomic svcWaitSynchronization svcSleepThread svcSendSyncRequest; do
		NX_LINK="$NX_LINK -Wl,--wrap=$f"
	done
	# The steps of opening the video decoder go to the log (video_nx2.c).
	for f in gsvOpenSync viddecInitialize viddecImagePoolCreate viddecOpenDecoder viddecDecoderInitialize viddecMakeImagePreference \
		gsvGetCpuImageDescriptor viddecDecoderRegisterImage gsvSyncCreateEvent gsvSyncFreeSlot viddecDecoderStart; do
		NX_LINK="$NX_LINK -Wl,--wrap=$f"
	done
	# When the screen shows each picture, and pictures with HDR (host_nx.c).
	NX_LINK="$NX_LINK -Wl,--wrap=vi2PresentLayer -Wl,--wrap=gsvCreateImage"
	# The arena spans the stack and alias regions, wherever they are in
	# the 512 GB of addresses (host_nx.c, host_reserve()).
	ARENA="(512UL<<30)"
else
	LIBNX=$DEVKITPRO/libnx
	GLLIBS=$PORTLIBS
	CPU="-march=armv8-a+crc+crypto -mtune=cortex-a57"
	PLATFORM="-D__SWITCH__"
	GL_LINK="-lEGL -lGLESv2 -lglapi -ldrm_nouveau"
	GL_NM="$GLLIBS/lib/libEGL.a $GLLIBS/lib/libGLESv2.a"
	NX_LINK="-lnx"
	ARENA="(256UL<<30)"
fi
{
	echo "/* Made by build-nx.sh. */"
	echo "struct gx_gl_entry { const char *name; void (*fn)(void); };"
	names=$(comm -12 \
		<( (thunks EGLAPIENTRY "$GLLIBS/include/EGL/egl.h"; thunks GL_APIENTRY "$GLLIBS/include/GLES2/gl2.h" "$GLLIBS/include/GLES3/gl32.h") | sort -u) \
		<(${CROSS}nm $GL_NM 2>/dev/null |
			awk '$2 == "T" { print $3 }' | sort -u))
	for n in $names; do echo "void $n(void);"; done
	echo "const struct gx_gl_entry gx_gl_table[] = {"
	for n in $names; do echo "	{ \"$n\", $n },"; done
	echo "	{ 0, 0 },"
	echo "};"
} >"$OUT/gl_table.c"
n=$(grep -c '^	{ "' "$OUT/gl_table.c") || true
echo "$n EGL and GLES functions"
[ "$n" -gt 0 ] || { echo "no EGL or GLES function found in $GL_NM"; exit 1; }

echo "== gx"
VERSION=${GX_VERSION:-$(sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' "$SRC/version.h")}
ARCH="$CPU -mtp=soft -fPIE"
# -iquote: LKL's host sources find their own headers, and nothing else does.
# The arena is as large as on the PC (Chromium fills 120 GB of addresses) if
# the console has that much to reserve.
CFLAGS="-g -O2 -Wall -ffunction-sections $ARCH $PLATFORM ${GX_1080P:+-DGX_1080P} -DGX_VERSION=\"$VERSION\" -DGX_ARENA_SIZE=$ARENA -DEMPTY_DISK=\"${EMPTY_DISK:?}\" \
	-DSTART_FONT_MEDIUM=\"${START_FONT_MEDIUM:?}\" -DSTART_FONT_REGULAR=\"${START_FONT_REGULAR:?}\" \
	-I$LIBNX/include ${FFMPEG:+-I$FFMPEG/include} -I$PORTLIBS/include -I$PORTLIBS/include/freetype2 -I$OUT/include -I$SRC/nx -I$SRC \
	-iquote $OUT/lkl"
objs=
for f in "$SRC"/tramp.S "$SRC"/data.S "$SRC"/nx/exception.S "$SRC"/gmem.c "$SRC"/gmem_low.c "$SRC"/gelf.c "$SRC"/gsys.c "$SRC"/print.c "$SRC"/nat.c "$SRC"/cdp.c "$SRC"/wl.c "$SRC"/glwin.c "$SRC"/video.c ${VIDEO:-} "$SRC"/picture.c "$SRC"/pace.c "$SRC"/beam.c "$SRC"/overlay.c "$SRC"/update.c "$SRC"/hostfs_nx.c "$SRC"/host_nx.c \
	"$OUT"/gl_table.c "$SRC"/../nro/source/nx_host.c "$OUT"/lkl/iomem.c "$OUT"/lkl/jmp_buf.c \
	"$OUT"/lkl/utils.c "$OUT"/lkl/virtio.c "$OUT"/lkl/virtio_net.c "$OUT"/lkl/virtio_blk.c \
	"$OUT"/lkl/net.c "$OUT"/lkl/fs.c; do
	o=$OUT/obj/$(basename "${f%.*}").o
	${CROSS}gcc $CFLAGS -c "$f" -o "$o"
	objs="$objs $o"
done
# Without the tables for unwinding (.eh_frame, 1.4 MB): nothing here catches an
# exception. The C runtime's own ends of them stay, which its start refers to.
sed 's|^\t\.eh_frame  .*|\t.eh_frame : { KEEP(*crtbegin.o(.eh_frame)) KEEP(*crtend.o(.eh_frame)) } :rodata\n\t/DISCARD/ : { *(.eh_frame .eh_frame.*) }|' \
	"$LIBNX/switch.ld" >"$OUT/switch.ld"
sed "s|%:getenv(DEVKITPRO [^)]*switch.ld)|$OUT/switch.ld|" "$LIBNX/switch.specs" >"$OUT/switch.specs"
# Mesa is C++ inside.
${CROSS}g++ -specs="$OUT/switch.specs" -g $ARCH -Wl,-Map,"$OUT/gx.map" -Wl,--wrap=lkl_syscall \
	$objs "$OUT/lkl-nro.o" ${FFMPEG:+-L$FFMPEG/lib} -L$GLLIBS/lib -L$PORTLIBS/lib -L$LIBNX/lib \
	-lavcodec -ldav1d -lavutil \
	$GL_LINK -lcurl -lfreetype -lbz2 -lpng -lturbojpeg -lz \
	$NX_LINK -lm -o "$OUT/gx.elf"
# nacptool knows twelve of the sixteen languages: the first one's name for the
# others (Korean, both kinds of Chinese and Brazilian Portuguese) too.
nacptool --create "Stremio (unofficial)" "${AUTHOR:-capibawa}" "$VERSION" "$OUT/gx.nacp"
for language in 12 13 14 15; do
	dd if="$OUT/gx.nacp" of="$OUT/gx.nacp" bs=768 count=1 seek=$language conv=notrunc status=none
done
elf2nro "$OUT/gx.elf" "$OUT/nx2-stremio.nro" --nacp="$OUT/gx.nacp" --icon="${ICON:?}"

