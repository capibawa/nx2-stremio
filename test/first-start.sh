# first-start.sh SECS [short|wrong|gone]: the first start as on the console: empty data disk, download from a stand-in for Stremio's server (first-server.py), unpacking,
# compiling (app-first.sqfs, first-image.sh). HOMEF=home-run-first.ext4 goes on where the last one stopped. Log: first.log
cd "$(dirname "$0")/.."; TOP=$PWD; N=$1; [ -n "$HOMEF" ] || { HOMEF=home-first.ext4; bash build/disk.sh gxw/$HOMEF; }; export LANE=2 NAME=stremio-first IMG=${IMG:-app-first.sqfs} HOMEF
truncate -s 400M gxw/$HOMEF   # as host_nx.c does with PROFILE_SIZE; gsys.c then has the file system fill it
python3 -I test/first-server.py start/test/s.pem start/test/s.key apk/tv.apk $2 > start/test/srv.log 2>&1 & P=$!; trap "kill $P" EXIT
QEMU=$TOP/qemu-new GX_FRAMES_EACH=200 GX_VIDEO=1 timeout $((N+40)) bash test/signed-in.sh $N 20 > ram2.log 2>&1; cp app2.log first.log
cp --sparse=always gxw/2/home-run.ext4 gxw/home-run-first.ext4; cat start/test/srv.log | head -5; grep -a 'start screen\|stremio-start\|gx: running\|dex2oat\|gx: fault' first.log | cut -c1-200 | head -40; ls gxw/2/frames | wc -l
