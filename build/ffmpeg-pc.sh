# ffmpeg-pc.sh: the same FFmpeg for the PC's gx (ARM64 Linux, run with qemu), in ff/pc
cd "$(dirname "$0")/.."; TOP=$PWD
cd $TOP/ff; cp ../src/hevc10/hevcdsp_inter_10_neon.c ffmpeg-9.1/libavcodec/aarch64/
docker run --rm $STOP -v $TOP/ff:/ff gx-bench bash -c '
mkdir -p /ff/pcb; cd /ff/pcb; [ ! -L src ] || unlink src   # with it there already, configure would write other paths into the library
export PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig
/ff/ffmpeg-9.1/configure --prefix=/ff/pc --enable-cross-compile --cross-prefix=aarch64-linux-gnu- --arch=aarch64 --target-os=linux --cpu=cortex-a78c --enable-pic \
	--pkg-config=pkg-config --disable-programs --disable-debug --disable-doc --disable-autodetect --disable-everything --disable-network \
	--disable-avdevice --disable-avfilter --disable-avformat --disable-swscale --disable-swresample --enable-pthreads --enable-libdav1d \
	--enable-decoder=h264,hevc,mpeg4,vp8,vp9,libdav1d --enable-bsf=vp9_superframe_split > configure.log || { tail -40 ffbuild/config.log; exit 1; }
make -j4 > make.log 2>&1 && make install > install.log 2>&1 || { tail -n 40 make.log install.log; exit 1; }
ls -la /ff/pc/lib'
