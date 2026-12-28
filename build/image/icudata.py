# icudata.py BADGING < NAMES: of the files of ICU's data, those with texts for languages that Stremio is not offered in, and the names of currencies and time zones in
# all but English: nothing shows any. ICU then falls back to its general texts. BADGING is "aapt dump badging" of the APK: the app's own languages name a country
# there (fr-FR), its libraries bring more
import re,sys
app=set(re.findall(r"'([a-z]{2,3})-[A-Z]{2}'",re.search(r'^locales: .*',open(sys.argv[1]).read(),re.M)[0])); assert 'en' in app and len(app)>20,app
app|={'root','res'}|{old for new,old in (('he','iw'),('id','in'),('nb','no'),('sr','sh')) if new in app}   # res: res_index.res; both names of a language are in use
for n in sys.stdin.read().split():
    m=re.fullmatch(r'(?:android/icu/impl/data/icudt\d+b/)?(?:(coll|curr|lang|zone|unit|region|rbnf)/)?([a-z]{2,3})(_\w+)?\.res',n)
    if m and (m[2] not in app or m[1] in ('curr','zone') and (m[3] or m[2] not in ('en','root','res'))): print(n)
