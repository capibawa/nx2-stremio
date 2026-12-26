# functions of Android that the app's classes call and the layer has not (MISSING) or that do nothing there (EMPTY:
# no code, or only a constant). usage: hollow.py LAYER.jar app.apk 'REGEX of the calling classes'   (androguard's python)
import collections,re,sys,zipfile
from loguru import logger; logger.remove()
from androguard.core.dex import DEX
def dexes(p):
    z=zipfile.ZipFile(p)
    for n in sorted(z.namelist()):
        if re.fullmatch(r'classes\d*\.dex',n): yield DEX(z.read(n))
have={}; parents={}
for d in dexes(sys.argv[1]):
    for c in d.get_classes():
        n=c.get_name(); parents[n]=[c.get_superclassname()]+list(c.get_interfaces())
        for m in c.get_methods():
            ops=None if m.get_code() is None else [i.get_name() for i in m.get_instructions()]
            hollow=ops is not None and len(ops)<4 and all(o.startswith(('const','return','nop')) for o in ops) and m.get_name()!='<init>'
            have[n,m.get_name(),m.get_descriptor().replace(' ','')]='EMPTY' if hollow else ''
def look(c,n,s):
    if (c,n,s) in have: return have[c,n,s]
    for p in parents.get(c,()):
        k=look(p,n,s)
        if k is not None: return k
called=collections.defaultdict(set)
for d in dexes(sys.argv[2]):
    for c in d.get_classes():
        if not re.match(sys.argv[3],c.get_name()): continue
        for m in c.get_methods():
            for i in m.get_instructions():
                x=i.get_name().startswith('invoke') and re.search(r'(Landroid/[^; ]+;)->(\S+?)(\(.*)$',i.get_output())
                if x and x[1] in parents: called[x[1],x[2],x[3].replace(' ','')].add(c.get_name()+'.'+m.get_name())
for (c,n,s),w in sorted(called.items()):
    k=look(c,n,s)
    if k!='': print(k or 'MISSING',c[1:-1],n+s,'| by',len(w),' '.join(sorted(w))[:150])
