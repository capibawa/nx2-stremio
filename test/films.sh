# films.sh: the films of the tests, into out/test/films/: a test picture and a 440 Hz tone. long.mkv (12 minutes), h264.mp4 and phone.mp4 (upright, but stored on its side, in full range) are for runs (walk.sh), the short ones for test/decoder/run.sh
O=out/test/films
set -e; mkdir -p $O; cd $O; exec 9> .lock; flock 9; export SVT_LOG=1   # the AV1 encoder: errors only
f() { local out=${!#}; [ -e $out ] || { ffmpeg -v error -y "${@:1:$#-1}" part.$out && mv part.$out $out; }; }
p() { echo "-f lavfi -i testsrc2=s=$1:r=$2:d=$3"; }   # SIZE RATE SECONDS
X="-c:v libx264 -preset veryfast -pix_fmt yuv420p" H="-c:v libx265 -preset ultrafast -x265-params log-level=error"

f $(p 1280x720 24000/1001 40) -f lavfi -i sine=440:r=48000:d=40 $X -g 48 -b:v 3M -c:a aac -ac 2 seg.mkv
f -stream_loop 17 -i seg.mkv -c copy long.mkv; f -i long.mkv -c copy h264.mp4
f $(p 320x180 24 300) -f lavfi -i sine=440:r=48000:d=300 -c:v libx264 -preset ultrafast -pix_fmt yuv420p -g 48 -c:a aac -ac 2 tiny.mkv   # for vulkan.sh, with these subtitles
[ -e addon.srt ] || for i in 0 1 2 3 4; do printf "$((i+1))\n00:0$i:00,000 --> 00:0$i:59,900\nI told you already, we do not have the time\nto wait here until somebody opens the door.\n\n"; done > addon.srt
f $(p 640x360 25 8) $X -bf 3 -g 50 h264s.mp4
f $(p 640x360 25 8) $X -bf 3 -x264-params open-gop=1:keyint=50 opengop.mkv
f $(p 320x180 25 4) -c:v libvpx-vp9 -deadline realtime -cpu-used 8 vp9.webm
f $(p 960x540 24 6) -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -pix_fmt yuv420p10le vp9_10.ivf
f $(p 960x540 24 6) -c:v libsvtav1 -preset 12 av1.mkv
f $(p 960x540 24 6) -c:v libsvtav1 -preset 12 -pix_fmt yuv420p10le av1b.mkv
f $(p 426x242 24 3) -c:v libsvtav1 -preset 12 -pix_fmt yuv420p10le av1odd.ivf   # no whole tiles, nothing said beside the film
f $(p 320x180 24 3) -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -pix_fmt yuv420p12le vp9_12.ivf
f $(p 640x360 25 6) $H -pix_fmt yuv420p10le hevcs.mkv
f -i hevcs.mkv -c copy -bsf:v hevc_mp4toannexb,dump_extra=freq=all hevcsets.ts   # parameter sets in front of every picture, as on discs
f $(p 960x540 24 6) $H -pix_fmt yuv422p10le hevc422.mkv
f $(p 960x540 24 6) $H -pix_fmt yuv444p12le hevc444.mkv
f $(p 1920x1080 60 6) $H -pix_fmt yuv420p10le hevc60.mkv
f $(p 640x360 24 3) $H small.ts; f $(p 1280x720 24 3) $H large.ts; cat small.ts large.ts > hevcsize.ts   # changes its size in the middle
[ -e phone.mp4 ] || { f $(p 720x1280 30 60) -f lavfi -i sine=440:r=48000:d=60 -vf scale=out_range=pc:out_color_matrix=bt709,format=yuv420p,transpose=cclock -color_range pc -colorspace bt709 $X -g 60 -c:a aac -ac 2 side.mp4
f -i side.mp4 -c copy -metadata:s:v rotate=270 phone.mp4; rm side.mp4; }
