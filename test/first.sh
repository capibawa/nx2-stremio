# first.sh [CASE...]: the first start as on the console, with the image as the console gets it: an empty data disk, Stremio's app downloaded from a stand-in for its server
# (first-server.py, port 443), unpacked and compiled. The other cases are what it says when something is wrong. In out/test/first-CASE: the log and the pictures
D=out/test/first; mkdir -p $D
[ -f $D/s.pem ] || ( cd $D; openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout ca.key -out ca.pem -days 365 -subj '/CN=first start test'
	openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout s.key -out s.csr -subj /CN=dl.strem.io
	openssl x509 -req -in s.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 365 -extfile <(echo subjectAltName=DNS:dl.strem.io) -out s.pem ) 2> /dev/null
if [ out/nx2-stremio.img -nt $D.sqfs ]; then   # the image, but it takes this machine for dl.strem.io
	T=out/image-first; rm -rf $T; cp -al out/image $T; rm $T/etc/hosts $T/etc/ssl/certs/ca-certificates.crt; printf '127.0.0.1 localhost\n10.0.2.2 dl.strem.io\n' > $T/etc/hosts
	cat out/image/etc/ssl/certs/ca-certificates.crt $D/ca.pem out/test/server/{ca,root}.pem > $T/etc/ssl/certs/ca-certificates.crt
	rm -f $D.sqfs; mksquashfs $T $D.sqfs -comp zstd -Xcompression-level 3 -b 1M -all-root -no-xattrs -quiet -no-progress || exit 1
fi
one() { # "CASE SECONDS MB SERVER MESSAGE": MESSAGE is what the log has to have in the end. Without one, Stremio's login page has to come
	read -r name seconds mb server message <<< "$1"; R=out/test/first-$name; mkdir -p $R
	ip link set lo up; bash build/disk.sh $R/empty.ext4 && truncate -s ${mb}M $R/empty.ext4   # as disk.c does with PROFILE_SIZE; gsys.c then has the file system fill it
	case $server in
	none) ;;
	card) export GX_CARD_APP=out/downloads/stremio.apk;;   # no server: the app is on the card
	other) export GX_CARD_APP=out/downloads/asm.jar;;
	*) python3 -I test/first-server.py $D/s.pem $D/s.key out/downloads/stremio.apk $server > $R/download.log 2>&1 &
	esac
	[ -n "$message" ] || export GX_INPUT=$PWD/test/presses/first.txt
	IMG=$D.sqfs HOME_DISK=$R/empty.ext4 GX_FRAMES_EACH=200 GX_VIDEO=1 UNTIL=$message bash test/run.sh first-$name $seconds; [ -z "$!" ] || kill $! 2> /dev/null
	: ${message:=gx: seen at}
	if ! grep -aqF "$message" $R/log; then echo "never said \"$message\": first-$name; last: $(grep -a 'start screen\|stremio-start:' $R/log | tail -n 1)"; return 1
	elif grep -aq 'gx: fault' $R/log; then echo "a fault: first-$name"; return 1
	else echo "ok: first-$name, \"$message\""; fi
}
# ${AT_ONCE:-4} at once, each with a network of its own, because the server's port is always the same
export -f one; export D
while read -r line; do [ $# = 0 ] || [[ " $* " = *" ${line%% *} "* ]] || continue; echo "$line"; done <<'END' | xargs -P${AT_ONCE:-4} -d'\n' -n1 unshare --net bash -c 'one "$0"'
start 300 400 whole
card 300 400 card
othercard 40 400 other stremio.apk on the SD card is not the right version
offline 40 400 none No connection to Stremio's server
short 40 400 short The download stopped
stall 70 400 stall The download stopped
wrong 40 400 wrong The download is not the right version of Stremio
gone 40 400 gone This version of Stremio is no longer on its server
full 40 64 whole The SD card is too full
END
