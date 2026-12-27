# run.sh [FILM[,MODE[,MS[,BEHIND]]]...]: test.c with gx's video.c and video_nx2.c plays the films of films.sh: H.264 with B-frames, VP9, AV1 and HEVC with 8 to 12 bits.
# THREADS=1: looks for races instead of wrong memory. In out/test/decoder: a log for each
G=projects/chromium-nx/gx S=address,undefined O=out/test/decoder; [ -z "$THREADS" ] || S=thread O=out/test/decoder-threads; mkdir -p $O
F="-g -O1 -Wall -fsanitize=$S -D__SWITCH2__ -Itest/decoder -I$G $(pkg-config --cflags libavformat libavcodec libavutil)"
gcc $F -Davcodec_send_packet=slow_send_packet -c $G/video.c -o $O/video.o && gcc $F test/decoder/test.c $O/video.o $G/video_nx2.c $G/pace.c -o $O/test $(pkg-config --libs libavformat libavcodec libavutil) -lm || exit 1
one() { # every picture as FFmpeg decoded it and in its order. hevcsize.ts is two films, so its time begins anew once. A film that starts late has to catch up soon
	log="$O/$1.log"; timeout 50 $O/test out/test/films/${1//,/ } > "$log" 2>&1; status=$?; last=$(grep '^first at' "$log")
	[ $1 = hevcsize.ts ] && back=1 || back=0
	[ $status = 0 ] && [[ $last = *" $back out of order"*" 0 copied wrong"* ]] && ! grep -q 'Sanitizer\|runtime error' "$log" &&
		{ [[ $1 != *,player,*,* ]] || [ "$(sed -n 's/.*, on time after \([0-9]*\) ms$/\1/p' "$log")" -lt 1500 ]; } && { echo "ok: $1"; return; }
	echo "FAILED: $1 ($status): ${last:-$(tail -n 1 "$log")}"; return 1
}
export -f one; export O ASAN_OPTIONS=detect_leaks=1
[ $# != 0 ] || set -- h264s.mp4 h264s.mp4,seek h264s.mp4,stall h264s.mp4,refuse opengop.mkv,middle vp9.webm vp9.webm,seek av1.mkv av1b.mkv vp9_10.ivf hevcs.mkv hevcs.mkv,seek hevcsize.ts hevc422.mkv hevc444.mkv hevc60.mkv \
	hevc60.mkv,seek hevc60.mkv,player,25 hevcs.mkv,player,30 hevcs.mkv,player,60 hevcs.mkv,player,41,400
printf '%s\n' "$@" | xargs -P4 -I{} bash -c 'one {}'
