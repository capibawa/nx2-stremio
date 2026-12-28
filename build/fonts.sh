# fonts.sh: out/fonts/: use/: Google's for the scripts and symbols that DejaVu lacks or that Android draws with them; alpine/: Roboto, emoji
set -eE -o pipefail; F=out/fonts P=/arm64/packages; rm -rf $F; mkdir -p $F/use $F/alpine
for s in naskh-arabic hebrew ethiopic thai devanagari gujarati gurmukhi tamil malayalam bengali telugu kannada oriya sinhala khmer lao myanmar tibetan symbols; do
	n=$(sed -E 's/-/ /g; s/\b(.)/\U\1/g; s/ //g' <<<$s); case $s in naskh-arabic) f=Noto${n}UI;; tibetan) f=NotoSerif$n;; symbols) f=NotoSans${n}2;; *) f=NotoSans$n;; esac
	tar --warning=no-unknown-keyword -xzf $P/font-noto-$s-[0-9]*.apk -C $F/use --strip-components=4 usr/share/fonts/noto/$f-Regular.ttf
done
for s in roboto noto-emoji; do tar --warning=no-unknown-keyword -xzf $P/font-$s-[0-9]*.apk -C $F/alpine --strip-components=4 --wildcards 'usr/share/fonts/*.ttf'; done
python3 build/image/unhint.py $F/use/*.ttf; ls -l $F/use | awk '{n+=$5} END {print NR-1, "fonts,", n, "bytes"}'
