# fonts, from Alpine's packages: noto/use/ (Google's for the scripts and symbols that DejaVu lacks or that Android draws with them), noto/alpine/ (Roboto, emoji)
set -e
cd "$(dirname "$0")/.."; TOP=$PWD; mkdir -p noto/apk noto/use noto/alpine
S="naskh-arabic hebrew ethiopic thai devanagari gujarati gurmukhi tamil malayalam bengali telugu kannada oriya sinhala khmer lao myanmar tibetan symbols"
docker run --rm --network host -e HTTPS_PROXY -v /etc/ssl/certs/ca-certificates.crt:/etc/ssl/certs/ca-certificates.crt:ro -v $TOP/noto/apk:/o alpine:edge \
	apk fetch -q --no-cache --keys-dir /usr/share/apk/keys/aarch64 --arch aarch64 -o /o font-roboto font-noto-emoji $(printf 'font-noto-%s ' $S)
for s in $S; do
	n=$(sed -E 's/-/ /g; s/\b(.)/\U\1/g; s/ //g' <<<$s); case $s in naskh-arabic) f=Noto$n;; tibetan) f=NotoSerif$n;; symbols) f=NotoSans${n}2;; *) f=NotoSans$n;; esac
	tar --warning=no-unknown-keyword -xzf noto/apk/font-noto-$s-[0-9]*.apk -C noto/use --strip-components=4 usr/share/fonts/noto/$f-Regular.ttf
done
for s in roboto noto-emoji; do tar --warning=no-unknown-keyword -xzf noto/apk/font-$s-[0-9]*.apk -C noto/alpine --strip-components=4 --wildcards 'usr/share/fonts/*.ttf'; done
rm -r noto/apk; python3 build/image/unhint.py noto/use/*.ttf; ls -l noto/use | awk '{n+=$5} END {print NR-1, "fonts,", n, "bytes"}'
