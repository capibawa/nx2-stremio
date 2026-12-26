# SECS [extra gx flags]: official Stremio TV in the layer, under the console's rules. LANE: a directory of its own, for runs side by side
cd /work; R=/work/$LANE; export GX_NO_SHARED=1 GX_KERNEL_ARGS="mem=192M loglevel=4 nohz=off" GX_FRAMES=$R/frames; mkdir -p $R; rm -rf $R/frames; mkdir $R/frames; cp ${HOMEF:-home.ext4} $R/home-run.ext4; I=${IMG:-app-test.sqfs}   # image.sh
E=; while read l; do E="$E -e $l"; done < /env.txt; S=$1; shift
# sandbox only: way out through its proxy
P=http://10.0.2.2:${HTTPS_PROXY##*:}; E="$E -e HTTPS_PROXY=$P -e https_proxy=$P -e NO_PROXY=localhost,127.0.0.1"
timeout -s KILL $S qemu-aarch64-static gx-out/gx ${QEMU:+gx-out/gx} -n -w -c 6 -p $R/home-run.ext4 $E -e NODE_EXTRA_CA_CERTS=/etc/ssl/certs/ca-certificates.crt -e TZ=${ZONE:-America/New_York} -e LANG=${TALK:-en_US} ${XENV:+-e $XENV} "$@" $I /usr/bin/stremio-start /usr/bin/android-translation-layer /root/stremio/stremio-tv.apk -X -Xmx${XMX:-512}m -X -Xusejit:false -X -Xnoimage-dex2oat -X -XX:DisableHSpaceCompactForOOM -X -Dhttps.proxyHost=10.0.2.2 -X -Dhttps.proxyPort=${HTTPS_PROXY##*:} $ART ${SIZE:--w 1280 -h 720} 2>&1; echo "status $?"
