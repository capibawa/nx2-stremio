# the core library compiled for a runtime without a boot image (d2o is the dex2oat of art.sh)
cd /tmp; J=/usr/lib/java/dex/art/core.jar
export LD_LIBRARY_PATH=/usr/lib/art ANDROID_ROOT=/usr ANDROID_DATA=/tmp; mkdir -p /tmp/o
# 24: with ART's usual 32, what is inlined makes the image 1 MB larger
/tmp/d2o -j4 --runtime-arg -Xbootclasspath:$J --core-without-image --image=/tmp/o/core.art --dex-file=$J --dex-location=$J --oat-file=/tmp/o/core.odex --instruction-set=arm64 --instruction-set-variant=generic --base=0x60000000 --host --avoid-storing-invocation --inline-max-code-units=24 $X
[ $? = 0 ] && ls -la /tmp/o/core.*
