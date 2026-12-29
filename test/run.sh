# run.sh NAME SECONDS [gx's options]: Stremio in the layer, on this PC, under the console's rules, with a pretend server for its account (stremio.py). It leaves log,
# server.log, frames/ (pictures) and home.ext4 (its data) in out/test/NAME. In the environment: IMG and HOME_DISK (other files than app.sqfs and home.ext4), UNTIL (the run ends 5 s after the log has this), what
# gx and stremio.py take from there, ZONE, TALK (its language), XMX (its memory), XENV, ART
# Java gets room for 11000 references from C in place of 51200: when the native side of the layer keeps something for each view, the app would end only after
# some 17 minutes on the way through its pages. With this it does within a
# walk: browse needs up to 9300 when this PC is busy, and 13500 or more if just one is kept for each view
R=out/test/$1 S=$2; shift 2; mkdir -p $R; rm -rf $R/frames; mkdir $R/frames; cp ${HOME_DISK:-out/test/home.ext4} $R/home.ext4; : > $R/log   # UNTIL is not to be found in the last run's
P=${HTTPS_PROXY##*:}; P=${P%/}   # a proxy of this machine, or none
port=$(python3 -Ic 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
timeout $((S+12)) python3 -I test/stremio.py $port ${P:-0} ${LOGIN:-20} $ANNOUNCE > $R/server.log 2>&1 & server=$!; sleep 1
E=; while read l; do E="$E -e $l"; done < test/env.txt
P=http://10.0.2.2:$port; E="$E -e HTTPS_PROXY=$P -e https_proxy=$P -e NO_PROXY=localhost,127.0.0.1"   # the only way out
export GX_NO_SHARED=1 GX_KERNEL_ARGS="mem=192M loglevel=4 nohz=off" GX_FRAMES=$PWD/$R/frames GX=${GX:-/work/gx-out/gx}
{ timeout -s KILL $S qemu-aarch64 $GX -n -w -c 6 -p $R/home.ext4 $E -e NODE_EXTRA_CA_CERTS=/etc/ssl/certs/ca-certificates.crt -e TZ=${ZONE:-America/New_York} -e LANG=${TALK:-en_US} ${XENV:+-e $XENV} "$@" \
	${IMG:-out/test/app.sqfs} /usr/bin/stremio-start /usr/bin/android-translation-layer /root/stremio/stremio-tv.apk -X -Xmx${XMX:-512}m -X -Xusejit:false -X -Xnoimage-dex2oat -X -Xjnigreflimit:11000 -X -XX:DisableHSpaceCompactForOOM -X -XX:HeapMaxFree=8m \
	-X -Dhttps.proxyHost=10.0.2.2 -X -Dhttps.proxyPort=$port $ART ${SIZE:--w 1280 -h 720} > $R/log 2>&1 & run=$!
	while [ -n "$UNTIL" ] && kill -0 $run; do ! grep -aqF "$UNTIL" $R/log || { sleep 5; pkill -KILL -P $run; break; }; sleep 1; done; wait $run; status=$?; } 2> /dev/null   # bash says so when the time is over
kill $server; tr -c '[:print:]\n' '.' < $R/log > $R/log.text; mv $R/log.text $R/log; python3 test/pictures.py $R/frames; exit $status
