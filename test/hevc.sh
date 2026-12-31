# hevc.sh: the transforms and the intra prediction against FFmpeg's plain C (src/hevc10/trtest.c), then the official test streams of HEVC through our fast code,
# with FFmpeg's own checksums of every picture (its FATE suite). The first time it fetches the streams, 81 MB, into out/test/fate/. In out/test/hevc.log: what
# FFmpeg's make said
set -e -o pipefail; S=$PWD/projects/ffmpeg H=$PWD/src/hevc10 F=$PWD/out/test/fate L=$PWD/out/test/hevc.log B=/tmp/hevc; U=https://fate-suite.ffmpeg.org/hevc-conformance/
mkdir -p $F/hevc-conformance $B/libavcodec/aarch64; cp $H/hevc*_10_neon.c $B/libavcodec/aarch64/
[ -e $F/fetched ] || { curl -sS --fail --retry 3 $U | sed -n 's/.*href="\([^"/?]*\.[^"/?]*\)".*/\1/p' | (cd $F/hevc-conformance; xargs -P8 -I{} curl -sS --fail --retry 3 -o {} $U{}); touch $F/fetched; }
cd $B; $S/configure --enable-cross-compile --arch=aarch64 --cross-prefix=aarch64-linux-gnu- --target-os=linux --cpu=cortex-a78c --extra-ldflags=-static --samples=$F \
	--disable-debug --disable-doc --disable-autodetect --disable-network --disable-everything --disable-ffplay --disable-ffprobe --enable-decoder=hevc --enable-parser=hevc \
	--enable-demuxer=hevc --enable-encoder=rawvideo,pcm_s16le --enable-muxer=framecrc,framemd5 --enable-protocol=file,pipe --enable-filter=scale > $L 2>&1 || { tail -n 20 $L; exit 1; }
make -j$(nproc) ffmpeg >> $L 2>&1 || { grep -m5 -i error $L; exit 1; }
aarch64-linux-gnu-gcc -O2 -Wall -static -I$S -I. $H/trtest.c libavcodec/libavcodec.a libavutil/libavutil.a -lm -o trtest; ./trtest 1 20
t=$(make fate-list 2> /dev/null | grep '^fate-hevc-\(conformance\|skip\)')
make -k -j$(nproc) $t THREADS=8 THREAD_TYPE=frame >> $L 2>&1 && r=0 || r=1
grep '^Test .* failed' $L || true; echo "$(grep -c '^TEST ' $L) streams, $(grep -c '^Test .* failed' $L) of them wrong"; exit $r
