# first-fail.sh: what the first start says when something is wrong (first-start.sh's parts, a quarter of a minute each, stall one minute)
cd "$(dirname "$0")/.."; TOP=$PWD; export IMG=app-first.sqfs QEMU=$TOP/qemu-new
one() { # NAME SERVER
	bash build/disk.sh gxw/home-$1.ext4; truncate -s ${SIZE_:-400M} gxw/home-$1.ext4
	[ $2 = none ] || { python3 -I test/first-server.py start/test/s.pem start/test/s.key apk/tv.apk $2 > start/test/$1.log 2>&1 & P=$!; }
	LANE=3 NAME=stremio-fail HOMEF=home-$1.ext4 timeout $((${SECS:-25}+35)) bash test/signed-in.sh ${SECS:-25} 20 > ram3.log 2>&1; [ $2 = none ] || kill $P
	echo "== $1"; grep -a 'start screen\|stremio-start:\|^status\|gx: running\|gx: fault' app3.log | grep -av '0 of 74\|(answered.*(answered' | cut -c1-220; rm gxw/home-$1.ext4
}
one unreachable none; one short short; SECS=60 one stall stall; one wrong wrong; one gone gone; SIZE_=64M one small ok
