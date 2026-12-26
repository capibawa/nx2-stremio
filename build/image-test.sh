# image-test.sh: gxw/app-test.sqfs, the image for runs here: image.sh's with the app in /stremio as stremio-start would leave it
cd "$(dirname "$0")/.."; TOP=$PWD
set -eE -o pipefail
S=$TOP/a64/astage; P=$TOP/a64/app; A=$TOP/a64/aot
sq() { rm -f $2; mksquashfs $1 $2 -comp zstd -Xcompression-level $3 -b 1M -all-root -no-xattrs -quiet -no-progress; }
# the same with the test certificate authorities and the core that trusts them (testca.py), for runs here
T=$TOP/a64/tstage; rm -rf $T; cp -al $S $T; cp -al $P $T/stremio;
mkdir -p $T/stremio/oat/arm64; cp $A/root/stremio/stremio-tv.apk $T/stremio/; cp $A/tmp/o/stremio-tv.{odex,vdex} $T/stremio/oat/arm64/
cp $S/usr/share/stremio/app $T/stremio/; cp $S/usr/share/stremio/layer $T/stremio/oat/arm64/
cd $T/etc/ssl/certs; rm ca-certificates.crt java/cacerts $T/stremio/lib/libstremio_core_kotlin.so
cat /etc/ssl/certs/ca-certificates.crt $TOP/mock/{ca,root}.pem > ca-certificates.crt; cp $S/etc/ssl/certs/java/cacerts java/; chmod u+w java/cacerts; cp $TOP/gxw/testcore.so $T/stremio/lib/libstremio_core_kotlin.so
for c in $TOP/mock/ca.pem $TOP/mock/root.pem; do keytool -importcert -noprompt -alias $(basename $c) -file $c -keystore java/cacerts -storepass changeit 2>/dev/null; done
sq $T $TOP/gxw/app-test.sqfs 3
H=$TOP/a64/home; rm -rf $H; mkdir -p $H; ln -s /stremio $H/stremio; bash $TOP/build/disk.sh $TOP/gxw/home.ext4 -d $H; truncate -s 400M $TOP/gxw/home.ext4   # for runs here, with the test image's app, as large as the console's
ls -la $TOP/gxw/app-test.sqfs $TOP/gxw/home*.ext4; du -sm $S
