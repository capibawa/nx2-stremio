# out/icu/icudt*.dat: the data of ICU's C library, which Java asks for the names of months, days, languages, countries, currencies and
# time zones. Alpine's usual one has them in English only, its full one in 800 languages: this keeps the app's (icudata.py)
# out/icu/libicuuc.so: ICU's code, one library with only what Java's libraries call (Alpine's three are 1.5 MB of the image, this one 1.1)
set -eE -o pipefail
I=out/icu; rm -rf $I; mkdir -p $I/apk/{en,files,new}
tar --warning=no-unknown-keyword -xzf /arm64/packages/icu-data-full-*.apk -C $I/apk --strip-components=4 --wildcards 'usr/share/icu/*/*.dat'
english=$(ls /arm64/image/usr/share/icu/*/icudt*.dat); d=$(basename $english); cp $english $I/apk/en/
aapt dump badging out/downloads/stremio.apk > $I/apk/app
names() { icupkg -l $I/apk/$1 2> $I/apk/said || true; test -s $I/apk/said || return 0; ! grep -v 'depends on missing item brkitr/' $I/apk/said >&2; }   # Alpine's usual file has no dictionaries either: Java has its own
names $d > $I/apk/all; names en/$d > $I/apk/english
# what the usual file has stays, but for sorting, units, spelled-out numbers, characters' names, words and lines: Java has its own for those.
# Of the rest, only what Java asks for, in the app's languages; no encodings (.cnv): Stremio names none
unused='(coll|translit|unit|rbnf)/|brkitr/(line|word|title)|unames\.icu|confusables\.cfu|.*\.spp'
{ { python3 -I build/image/icudata.py $I/apk/app < $I/apk/all; grep -vE '^((curr|lang|region|zone)/)?[^/]*\.res$' $I/apk/all; } | grep -vxFf $I/apk/english
  grep -E "^($unused)" $I/apk/all | grep -vE '^(coll/res_index|unit/(root|en|pool))\.res$'; } > $I/apk/skip
grep -vxFf $I/apk/skip $I/apk/all > $I/apk/keep.txt
(cd $I/apk; icupkg -x keep.txt -d files $d)
# Taiwan's times have the letter B (at night, in the afternoon...), which Android 10's Java does not know: it ends the app.
# Android's own data has "a" there (a.m., p.m.). pool.res holds what several languages share
python3 -I - $I/apk/files/{zh_Hant,pool}.res <<'P'
import sys
for f in sys.argv[1:]:
    d=open(f,'rb').read(); new=d
    for time in 'Bh:mm','Bh\u6642': new=new.replace(time.encode('utf-16-le'),('a'+time[1:]).encode('utf-16-le'))
    assert new!=d,f; open(f,'wb').write(new)
P
(cd $I/apk/files; gencmn -d ../new -n ${d%.dat} 0 ../keep.txt)
names new/$d | cmp - $I/apk/keep.txt; mv $I/apk/new/$d $I/; rm -r $I/apk; ls -l $I/$d
L=/arm64/image/usr/lib; J=$L/java/dex/art/natives
comm -12 <(llvm-nm -Duj $J/lib{javacore,openjdk}.so | grep -v ':\|^$' | sort -u) <(llvm-nm -Dj --defined-only $L/libicu{uc,i18n}.so.?? | grep -v ':\|^$' | sort -u) > $I/names
bash build/cc64.sh -shared -Wl,-Bsymbolic,--gc-sections,-soname,libicuuc.so,--version-script=<(echo "{ global:"; sed 's/$/;/' $I/names; echo "local: *; };") -o $I/libicuuc.so $(sed 's/^/-Wl,-u,/' $I/names) -l:libicui18n.a -l:libicuuc.a -l:libicudata.a -lstdc++
llvm-nm -Dj --defined-only $I/libicuuc.so | sort | cmp - $I/names; ls -l $I/libicuuc.so
