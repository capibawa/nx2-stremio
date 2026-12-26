# texts.py INSTALLED IMAGE OUT: the licence files of Alpine's packages (apk's database INSTALLED) that have a file in the folder IMAGE, taken from the sources that Alpine built them from: OUT/ORIGIN.txt.
# Names on the last line are left to be looked up by hand. A text that is there already is not fetched again.
import io,os,re,subprocess,sys,tarfile,zipfile
import licences
from licences import fetch,recipe
installed,image,out=sys.argv[1:]
os.makedirs(out,exist_ok=True)
WANTED=re.compile(r'(copying|licen[cs]e|copyright|notice|ofl|ftl|unlicense)[^/]*$|/(copying|licen[cs]es?)/[^/]+$',re.I)
CODE=re.compile(r'\.(c|h|cpp|py|sh|pl|js|rs|go|java|html|xml|svg|png|m4|am|in|ui|build|patch)$',re.I)

def files(data):
    if data[:2]==b'PK':
        z=zipfile.ZipFile(io.BytesIO(data)); yield from ((i.filename,lambda i=i:z.read(i)) for i in z.infolist())
    else:
        if data[:4]==b'\x28\xb5\x2f\xfd': data=subprocess.run(['zstd','-dc'],input=data,check=True,stdout=subprocess.PIPE).stdout
        with tarfile.open(fileobj=io.BytesIO(data)) as t: yield from ((m.name,lambda m=m:t.extractfile(m).read()) for m in t if m.isfile())

missing=[]
for origin,p in sorted({p['o']:p for p in licences.shipped(installed,image)}.items()):
    path=f'{out}/{origin}.txt'
    if os.path.exists(path): continue
    texts={}
    try:
        for name,url,_ in recipe(p)[1]:
            if 'raw.githubusercontent.com/alpinelinux/aports' in url or re.search(r'\.(patch|diff|asc|sig)$',url): continue
            for name,read in files(fetch(url)):
                if name.count('/')<=2 and WANTED.search(name) and not CODE.search(name): texts.setdefault(read().decode('utf-8','replace').strip(),name)
    except Exception as e: print(origin,type(e).__name__,str(e)[:150],flush=True)
    if not texts: missing.append(origin); continue
    with open(path,'w') as f:
        for text,name in texts.items(): f.write(f"==== {name} ====\n\n{text}\n\n")
    print(origin,len(texts),sum(map(len,texts)),flush=True)
print('left:',*missing)
