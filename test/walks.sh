# walks.sh WALK:EACH ...: runs one after another, each with its own log (a-WALK.txt), summary (one-WALK.log) and pictures (/tmp/fr-WALK). LANE=N: beside another one
cd "$(dirname "$0")/.."; TOP=$PWD; F=gxw/${LANE:+$LANE/}frames
for w in "$@"; do n=${w%:*}; rm -f one-$n.png a-$n.txt run-$n.done; QEMU=$TOP/qemu-new MAXT=${MAXT:-400} GX_SCREEN=${SCREEN:-60} RATE=${RATE:-20000} DIRECT=1 FIRST=${FILM:-long.mkv} LAST=60 bash test/walk.sh $n ${w#*:} > one-$n.log 2>&1; mkdir -p /tmp/fr-$n; rm -f /tmp/fr-$n/*; cp $F/*.ppm /tmp/fr-$n/; touch run-$n.done; done
