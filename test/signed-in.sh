# test/run.sh with the pretend login server (stremio.py): signed-in.sh SECS LOGIN_AT_SECS [flags]
S=$1; L=$2; shift 2; PORT=$((18080+${LANE:-0})); P=${HTTPS_PROXY##*:}; P=${P%/}; P=${P:-0}   # a proxy of this machine, or none
timeout $((S+12)) python3 -I /tmp/w/test/stremio.py $PORT $P $L $ANNOUNCE > /tmp/w/mock/m$LANE.log 2>&1 & M=$!; sleep 1
export HTTPS_PROXY=http://127.0.0.1:$PORT; bash /tmp/w/test/run.sh $S "$@"; kill $M
