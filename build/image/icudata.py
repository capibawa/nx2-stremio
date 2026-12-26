# icudata.py BADGING < NAMES: of the files of ICU's data, those with texts for languages that Stremio is not offered in, and those of
# parts of ICU that nothing here calls. ICU then falls back to its general texts. BADGING is "aapt dump badging" of the APK: the app's
# own languages name a country there (fr-FR), its libraries bring more
import re,sys
app=set(re.findall(r"'([a-z]{2,3})-[A-Z]{2}'",re.search(r'^locales: .*',open(sys.argv[1]).read(),re.M)[0])); assert 'en' in app and len(app)>20,app
app|={'root','res'}|{old for new,old in (('he','iw'),('id','in'),('nb','no'),('sr','sh')) if new in app}   # res: res_index.res; both names of a language are in use
# Java's own copy, beside that of the C library (icu.sh): what is only for sorting, units, spelled-out numbers, characters' names and
# look-alikes, and the names of languages and countries, which Java asks the C library for
unused=re.compile(r'android/icu/impl/(duration/|data/icudt\d+b/((coll|unit|rbnf|lang|region)/|(unames\.icu|confusables\.cfu)$))')
for n in sys.stdin.read().split():
    if unused.match(n): print(n); continue
    m=re.fullmatch(r'(?:android/icu/impl/data/icudt\d+b/)?(?:(?:coll|curr|lang|zone|unit|region|rbnf)/)?([a-z]{2,3})(?:_\w+)?\.res',n)
    if m and m[1] not in app: print(n)
