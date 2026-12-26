# first-image.sh: the image as the console gets it (after image.sh), but it takes this machine for dl.strem.io: gxw/app-first.sqfs
cd "$(dirname "$0")/.."; TOP=$PWD
set -e; D=$TOP/start/test; S=$TOP/a64/astage; T=$TOP/a64/fstage; mkdir -p $D; cd $D
[ -f s.pem ] || { openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout ca.key -out ca.pem -days 365 -subj '/CN=first start test' 2>/dev/null
 openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout s.key -out s.csr -subj /CN=dl.strem.io 2>/dev/null
 openssl x509 -req -in s.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 365 -extfile <(echo subjectAltName=DNS:dl.strem.io) -out s.pem 2>/dev/null; }
rm -rf $T; cp -al $S $T; rm $T/etc/hosts $T/etc/ssl/certs/ca-certificates.crt; printf '127.0.0.1 localhost\n10.0.2.2 dl.strem.io\n' > $T/etc/hosts
cat $S/etc/ssl/certs/ca-certificates.crt ca.pem $TOP/mock/{ca,root}.pem > $T/etc/ssl/certs/ca-certificates.crt
rm -f $TOP/gxw/app-first.sqfs; mksquashfs $T $TOP/gxw/app-first.sqfs -comp zstd -Xcompression-level 3 -b 1M -all-root -no-xattrs -quiet -no-progress; ls -la $TOP/gxw/app-first.sqfs
