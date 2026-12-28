# fonts.sh: out/fonts/, the image's fonts: Android's default one, Roboto; for other scripts Google's, as Android has; for what they lack DejaVu, the app's own
# fallback font and emoji. All are Alpine's packages but the app's, some made smaller
set -eE -o pipefail; F=out/fonts P=/arm64/packages; rm -rf $F; mkdir -p $F
font() { tar --warning=no-unknown-keyword -xzf $P/font-$1-[0-9]*.apk -C $F --strip-components=4 --wildcards "${@:2}"; }
for s in naskh-arabic hebrew ethiopic thai devanagari gujarati gurmukhi tamil malayalam bengali telugu kannada oriya sinhala khmer lao myanmar tibetan symbols; do
	n=$(sed -E 's/-/ /g; s/\b(.)/\U\1/g; s/ //g' <<<$s); case $s in naskh-arabic) f=Noto${n}UI;; tibetan) f=NotoSerif$n;; symbols) f=NotoSans${n}2;; *) f=NotoSans$n;; esac
	font noto-$s "*/$f-Regular.ttf"
done
python3 build/fonts/unhint.py $F/*.ttf
font roboto '*/Roboto-'{Light,Regular,Medium,Bold,Italic,BoldItalic}.ttf; cp /arm64/image/usr/share/fonts/dejavu/DejaVuSans{,-Bold}.ttf $F/
unzip -q -j out/downloads/stremio.apk assets/droid-sans-fallback.ttf -d $F
font noto-emoji '*/NotoColorEmoji.ttf'; python3 build/fonts/emoji.py $F/NotoColorEmoji.ttf
python3 build/fonts/symbols.py $F/NotoSansSymbols2-Regular.ttf $F
diff <(grep -oE '[A-Za-z0-9-]+\.ttf' image/usr/share/atl/system/etc/fonts.xml | sort) <(ls $F | sort)   # Android's list names just the fonts that are there
ls -l $F
