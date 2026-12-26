# alpine.sh: a64/atl: Alpine's packages for the image; a64/atldev: with headers, for this machine's compiler; a64/aot: where the Java is compiled
set -eE -o pipefail; cd "$(dirname "$0")/.."; TOP=$PWD
docker run --rm --network host -e HTTPS_PROXY -v /etc/ssl/certs/ca-certificates.crt:/ca.crt:ro -v $TOP/a64:/o -v $TOP/build:/b:ro alpine:edge sh /b/roots.sh
cp -a a64/atl/. a64/aot/; mkdir -p a64/aot/{tmp,proc,dev} a64/atldev/{tmp,proc,dev}
for d in aot atldev; do chroot a64/$d /bin/busybox --install -s; done
# Alpine keeps only the newest packages: say so when they are not those of the last release (licences/README.md)
moved=$(awk -F'|' 'NR==FNR { gsub(/ /, ""); if ($3 ~ /-r[0-9]+$/) was[$2]=$3; next } /^P:/ { p=substr($0,3) } /^V:/ && p in was && was[p]!=substr($0,3) { print p, was[p], "is now", substr($0,3) }' \
	licences/README.md a64/atl/lib/apk/db/installed)
[ -z "$moved" ] || { echo "$moved"; [ -n "$NEW_PACKAGES" ] || { echo "These packages are not the tested ones. To use them: NEW_PACKAGES=1 make"; exit 1; }; }
