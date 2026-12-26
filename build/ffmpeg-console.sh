# ffmpeg-console.sh: FFmpeg 9.1 for the Switch 2, with fast code for HEVC of 10 bits (src/hevc10/), as static libraries in ff/nx
cd "$(dirname "$0")/.."; TOP=$PWD
cd $TOP/ff; cp ../src/hevc10/hevcdsp_inter_10_neon.c ffmpeg-9.1/libavcodec/aarch64/
docker run --rm $STOP -v $TOP/ff:/ff ounce-full bash -c '
set -e
export DEVKITPRO=/opt/devkitpro; . $DEVKITPRO/devkita64.sh; export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/portlibs/switch/bin:$PATH
CPU="$(sed -n "s/^SWITCH2_CPU[[:space:]]*:=[[:space:]]*//p" $DEVKITPRO/libounce/switch2_cpu.mk)"
F="-D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE $CPU -mtp=soft -fPIC -ftls-model=local-exec -ffunction-sections -fdata-sections -I$DEVKITPRO/portlibs/switch/include -isystem $DEVKITPRO/libounce/include"
mkdir -p /ff/nxb; cd /ff/nxb; [ ! -L src ] || unlink src   # with it there already, configure would write other paths into the library
/ff/ffmpeg-9.1/configure --prefix=/ff/nx --enable-cross-compile --cross-prefix=aarch64-none-elf- --arch=aarch64 --target-os=none --enable-pic \
	--pkg-config=aarch64-none-elf-pkg-config --extra-cflags="$F" --extra-ldflags="-specs=$DEVKITPRO/libounce/switch.specs -mtp=soft -fPIE -L$DEVKITPRO/portlibs/switch/lib -L$DEVKITPRO/libounce/lib" --extra-libs="-lounce -lm" \
	--disable-runtime-cpudetect --disable-programs --disable-debug --disable-doc --disable-autodetect --disable-everything --disable-network \
	--disable-avdevice --disable-avfilter --disable-avformat --disable-swscale --disable-swresample --enable-pthreads --enable-libdav1d \
	--enable-decoder=h264,hevc,mpeg4,vp8,vp9,libdav1d --enable-bsf=vp9_superframe_split > configure.log || { tail -40 ffbuild/config.log; exit 1; }
make -j4 > make.log 2>&1 && make install > install.log 2>&1 || { tail -n 40 make.log install.log; exit 1; }
ls -la /ff/nx/lib'
