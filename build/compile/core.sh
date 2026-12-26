# the core library compiled for a runtime without a boot image (d2o built by dex2oat.sh)
cd /tmp; J=/usr/lib/java/dex/art; A=; B=
for n in core-oj bouncycastle core-libart okhttp wolfssljni; do f=$J/$n-hostdex.jar; A="$A --dex-file=$f --dex-location=$f"; B=$B${B:+:}$f; done
export LD_LIBRARY_PATH=/usr/lib/art ANDROID_ROOT=/usr ANDROID_DATA=/tmp; mkdir -p /tmp/o
# classes that neither the app nor the layer can reach stay interpreted: the longest of them, by the start of their names. A wrong one is only slower
export D2O_SKIP=$(echo $(cat /tmp/core.skip) | tr ' ' :)
/tmp/d2o -j4 --runtime-arg -Xbootclasspath:$B --core-without-image --image=/tmp/o/core.art $A --oat-file=/tmp/o/core.odex --instruction-set=arm64 --instruction-set-variant=generic --base=0x60000000 --host --avoid-storing-invocation $X
echo done $?; ls -la /tmp/o/core.*
