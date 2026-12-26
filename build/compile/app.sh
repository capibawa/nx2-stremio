# compile a jar/apk: test/in-container.sh in out context
cd /tmp; J=/usr/lib/java/dex/art; B=
for n in core-oj bouncycastle core-libart okhttp wolfssljni; do B=$B${B:+:}$J/$n-hostdex.jar; done
export LD_LIBRARY_PATH=/usr/lib/art ANDROID_ROOT=/usr ANDROID_DATA=/tmp; mkdir -p $(dirname $2)
/tmp/d2o -j${JOBS:-4} --runtime-arg -Xbootclasspath:$B --runtime-arg -Xmx1g --boot-image=${BI:-/none/boot.art} --dex-file=$1 --oat-file=$2 ${3:+--class-loader-context=$3} --instruction-set=arm64 --instruction-set-variant=generic --host $X
echo done $?; ls -la $2 ${2%.*}.vdex
