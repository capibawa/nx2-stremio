set -e -o pipefail
cat /ca.crt >> /etc/ssl/certs/ca-certificates.crt; echo https://dl-cdn.alpinelinux.org/alpine/edge/testing >> /etc/apk/repositories
R=/o/atl; rm -rf $R /o/atldev; mkdir -p $R/etc/apk; cp /etc/apk/repositories $R/etc/apk/; cp -r /etc/apk/keys $R/etc/apk/; cp /usr/share/apk/keys/aarch64/* $R/etc/apk/keys/
apk add --root $R --arch aarch64 --initdb --no-scripts android-translation-layer font-dejavu ca-certificates-bundle tzdata busybox 2>&1 | tail -3
D=/o/atldev; cp -a $R $D
apk add --root $D --arch aarch64 --no-scripts art_standalone-dev bionic_translation-dev musl-dev gcc libstdc++-dev libwebp-dev zlib-static $(cat /b/devdeps) 2>&1 | tail -5
du -sm $R $D
