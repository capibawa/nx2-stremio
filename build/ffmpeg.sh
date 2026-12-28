# ffmpeg.sh console|pc: FFmpeg with fast code for HEVC of 10 bits (src/hevc10/), as static libraries in out/ffmpeg/: for the Switch 2 (in the container
# console), or for the gx of the tests, which is a program for ARM64 Linux (in tests)
set -eE -o pipefail; S=$PWD/projects/ffmpeg O=$PWD/out/ffmpeg/$1 B=/tmp/ffmpeg; mkdir -p $B/libavcodec/aarch64; cp src/hevc10/hevcdsp_inter_10_neon.c $B/libavcodec/aarch64/
case $1 in
console)
	export DEVKITPRO=/opt/devkitpro; . $DEVKITPRO/devkita64.sh; export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/portlibs/switch/bin:$PATH
	D=$DEVKITPRO/libounce; CPU=$(sed -n 's/^SWITCH2_CPU[[:space:]]*:=[[:space:]]*//p' $D/switch2_cpu.mk)
	target=(--cross-prefix=aarch64-none-elf- --target-os=none --pkg-config=aarch64-none-elf-pkg-config --disable-runtime-cpudetect --extra-libs="-lounce -lm"
		--extra-cflags="-D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE $CPU -mtp=soft -fPIC -ftls-model=local-exec -ffunction-sections -fdata-sections -I$DEVKITPRO/portlibs/switch/include -isystem $D/include"
		--extra-ldflags="-specs=$D/switch.specs -mtp=soft -fPIE -L$DEVKITPRO/portlibs/switch/lib -L$D/lib");;
pc)	export PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig; target=(--cross-prefix=aarch64-linux-gnu- --target-os=linux --pkg-config=pkg-config --cpu=cortex-a78c);;
esac
cd $B   # always a new folder: in a used one configure writes other paths into the library, and make keeps what another compiler made
$S/configure --prefix=$O --enable-cross-compile --arch=aarch64 --enable-pic "${target[@]}" \
	--disable-programs --disable-debug --disable-doc --disable-autodetect --disable-everything --disable-network \
	--disable-avdevice --disable-avfilter --disable-avformat --disable-swscale --disable-swresample --enable-pthreads --enable-libdav1d \
	--enable-decoder=h264,hevc,mpeg4,vp8,vp9,libdav1d --enable-parser=av1 --enable-bsf=vp9_superframe_split || { tail -40 ffbuild/config.log; exit 1; }
make -j$(nproc) install-libs install-headers REVISION=$(cat $S/RELEASE)   # else the version is asked of git
ls -la $O/lib
