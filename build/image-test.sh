# image-test.sh: out/test/app.sqfs, the image for runs on a PC: image.sh's with the app in /stremio as stremio-start would leave it, the test certificate
# authorities and the core that trusts them (testca.py)
set -eE -o pipefail; S=$PWD/out/image T=$PWD/out/image-test J=$PWD/out/java D=$PWD/out/test
rm -rf $T; cp -al $S $T; cp -al out/app $T/stremio; mkdir -p $T/stremio/oat/arm64; cp $J/stremio-tv.apk $T/stremio/; cp $J/stremio-tv.{odex,vdex} $T/stremio/oat/arm64/
cp $S/usr/share/stremio/app $T/stremio/; cp $S/usr/share/stremio/layer $T/stremio/oat/arm64/
rm $T/stremio/lib/libstremio_core_kotlin.so; cp $D/server/testcore.so $T/stremio/lib/libstremio_core_kotlin.so
python3 -I test/fewrefs.py $T/usr/lib/art/libart.so
cd $T/etc/ssl/certs; rm ca-certificates.crt java/cacerts; cat /etc/ssl/certs/ca-certificates.crt $D/server/{ca,root}.pem > ca-certificates.crt; cp $S/etc/ssl/certs/java/cacerts java/; chmod u+w java/cacerts
for c in ca root; do keytool -importcert -noprompt -alias $c -file $D/server/$c.pem -keystore java/cacerts -storepass changeit 2>/dev/null; done; cd /w
rm -f $D/app.sqfs; mksquashfs $T $D/app.sqfs -comp zstd -Xcompression-level 3 -b 1M -all-root -no-xattrs -quiet -no-progress
H=out/home; rm -rf $H; mkdir -p $H; ln -s /stremio $H/stremio; bash build/disk.sh $D/home.ext4 -d $H; truncate -s 400M $D/home.ext4; ls -la $D   # as large as the console's
