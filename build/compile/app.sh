# compile a jar/apk: app.sh IN OUT [CONTEXT]
cd /tmp
export LD_LIBRARY_PATH=/usr/lib/art ANDROID_ROOT=/usr ANDROID_DATA=/tmp; mkdir -p $(dirname $2)
/tmp/d2o -j${JOBS:-4} --runtime-arg -Xmx1g --boot-image=${BI:-/none/boot.art} --dex-file=$1 --oat-file=$2 ${3:+--class-loader-context=$3} --instruction-set=arm64 --instruction-set-variant=generic --host $X
[ $? = 0 ] && ls -la $2 ${2%.*}.vdex
