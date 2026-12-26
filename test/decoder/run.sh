# builds test.c with video.c and video_nx2.c for this PC and plays the test videos: H.264 with B-frames, VP9, AV1 and HEVC with 8 to 12 bits. THREADS=1: looks for races instead of wrong memory
cd "$(dirname "$0")/../.."; TOP=$PWD
cd $TOP/test/decoder; G=$TOP/gxsrc/gx; S=address,undefined; O=test; [ -n "$THREADS" ] && S=thread O=testt
F="-g -O1 -Wall -fsanitize=$S -D__SWITCH2__ -I. -I$G $(pkg-config --cflags libavformat libavcodec libavutil)"
gcc $F -Davcodec_send_packet=slow_send_packet -c $G/video.c -o $O-video.o && gcc $F test.c $O-video.o $G/video_nx2.c $G/pace.c -o $O $(pkg-config --libs libavformat libavcodec libavutil) -lm || exit 1
M=$TOP/media; export ASAN_OPTIONS=detect_leaks=1
one() { echo "== $*"; timeout 50 ./$O "$@" 2>&1 | grep -v "heap has\|: step: " | cut -c1-290 | tail -${N:-9}; }

rm -f out1??.log; i=100; for t in ${ONLY:+"$ONLY"} $([ -n "$ONLY" ] || echo h264s.mp4 "h264s.mp4,seek" "h264s.mp4,stall" "h264s.mp4,refuse" "opengop.mkv,middle" vp9.webm "vp9.webm,seek" av1.mkv av1b.mkv vp9_10.ivf hevcs.mkv "hevcs.mkv,seek" hevcsize.ts hevc422.mkv hevc444.mkv hevc60.mkv "hevc60.mkv,seek" "hevc60.mkv,player,25" "hevcs.mkv,player,30" "hevcs.mkv,player,60"); do i=$((i+1)); one $M/${t//,/ } > out$i.log & [ $((i%4)) = 0 ] && wait; done; wait; cat out1??.log
