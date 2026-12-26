# alpine.sh: a64/atl: Alpine's packages for the image; a64/atldev: with headers, for this machine's compiler; a64/aot: where the Java is compiled
set -eE -o pipefail; cd "$(dirname "$0")/.."; TOP=$PWD
docker run --rm --network host -e HTTPS_PROXY -v /etc/ssl/certs/ca-certificates.crt:/ca.crt:ro -v $TOP/a64:/o -v $TOP/build:/b:ro alpine:edge sh /b/roots.sh
cp -a a64/atl/. a64/aot/; mkdir -p a64/aot/{tmp,proc,dev} a64/atldev/{tmp,proc,dev}
for d in aot atldev; do chroot a64/$d /bin/busybox --install -s; done
