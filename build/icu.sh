# icu/icudt*.dat: the data of ICU's C library, which Java asks for the names of months, days, languages, countries, currencies and
# time zones. Alpine's usual one has them in English only, its full one in 800 languages: this keeps the app's (icudata.py)
# icu/libicuuc.so: ICU's code, one library with only what Java's libraries call (Alpine's three are 1.5 MB of the image, this one 1.1)
set -eE -o pipefail
cd "$(dirname "$0")/.."; TOP=$PWD; rm -rf icu; mkdir -p icu/apk/{en,files,new}
docker run --rm --network host -e HTTPS_PROXY -v /etc/ssl/certs/ca-certificates.crt:/etc/ssl/certs/ca-certificates.crt:ro -v $TOP/icu/apk:/o alpine:edge \
	apk fetch -q --no-cache --keys-dir /usr/share/apk/keys/aarch64 --arch aarch64 -o /o icu-data-full
tar --warning=no-unknown-keyword -xzf icu/apk/icu-data-full-*.apk -C icu/apk --strip-components=4 --wildcards 'usr/share/icu/*/*.dat'
english=$(ls a64/atl/usr/share/icu/*/icudt*.dat); d=$(basename $english); cp $english icu/apk/en/; test -s icu/apk/$d   # else the packages in a64/atl are of another version
docker run --rm -v $TOP/apk:/a:ro atl-build aapt dump badging /a/tv.apk > icu/apk/app
names() { docker run --rm -v $TOP/icu/apk:/o atl-build icupkg -l /o/$1 2> icu/apk/said || true; test -s icu/apk/said || return 0; ! grep -v 'depends on missing item brkitr/' icu/apk/said >&2; }   # Alpine's usual file has no dictionaries either: Java has its own
names $d > icu/apk/all; names en/$d > icu/apk/english
# what the usual file has stays, but for sorting, units, spelled-out numbers, characters' names, words and lines: Java has its own for those.
# Of the rest, only what Java asks for, in the app's languages; no encodings (.cnv): Stremio names none
unused='(coll|translit|unit|rbnf)/|brkitr/(line|word|title)|unames\.icu|confusables\.cfu|.*\.spp'
{ { python3 -I build/image/icudata.py icu/apk/app < icu/apk/all; grep -vE '^((curr|lang|region|zone)/)?[^/]*\.res$' icu/apk/all; } | grep -vxFf icu/apk/english
  grep -E "^($unused)" icu/apk/all | grep -vE '^(coll/res_index|unit/(root|en|pool))\.res$'; } > icu/apk/skip
grep -vxFf icu/apk/skip icu/apk/all > icu/apk/keep.txt
docker run --rm -v $TOP/icu/apk:/o -w /o atl-build icupkg -x keep.txt -d files $d
# Taiwan's times have the letter B (at night, in the afternoon...), which Android 10's Java does not know: it ends the app.
# Android's own data has "a" there (a.m., p.m.). pool.res holds what several languages share
python3 -I - icu/apk/files/{zh_Hant,pool}.res <<'P'
import sys
for f in sys.argv[1:]:
    d=open(f,'rb').read(); new=d
    for time in 'Bh:mm','Bh\u6642': new=new.replace(time.encode('utf-16-le'),('a'+time[1:]).encode('utf-16-le'))
    assert new!=d,f; open(f,'wb').write(new)
P
docker run --rm -v $TOP/icu/apk:/o -w /o/files atl-build gencmn -d /o/new -n ${d%.dat} 0 ../keep.txt
names new/$d | cmp - icu/apk/keep.txt; mv icu/apk/new/$d icu/; rm -r icu/apk; ls -l icu/$d
L=a64/atl/usr/lib; J=$L/java/dex/art/natives
comm -12 <(llvm-nm -Duj $J/lib{javacore,openjdk}.so | grep -v ':\|^$' | sort -u) <(llvm-nm -Dj --defined-only $L/libicu{uc,i18n}.so.?? | grep -v ':\|^$' | sort -u) > icu/names
bash build/cc64.sh -shared -Wl,-Bsymbolic,--gc-sections,-soname,libicuuc.so,--version-script=<(echo "{ global:"; sed 's/$/;/' icu/names; echo "local: *; };") -o icu/libicuuc.so $(sed 's/^/-Wl,-u,/' icu/names) -l:libicui18n.a -l:libicuuc.a -l:libicudata.a -lstdc++
llvm-nm -Dj --defined-only icu/libicuuc.so | sort | cmp - icu/names; ls -l icu/libicuuc.so
