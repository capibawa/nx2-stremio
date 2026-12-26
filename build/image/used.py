# which of the image's libraries the app can reach; the others are deleted with --delete: used.py ROOT [--delete]
import os,re,subprocess,sys
R=sys.argv[1].rstrip('/'); N='/usr/lib/java/dex/android_translation_layer/natives'
dirs=[N,'/usr/lib/java/dex/art/natives','/usr/lib/art','/usr/lib','/lib','/stremio/lib','/usr/lib/libbsd']
where={}
for d in dirs:
    for f in (os.listdir(R+d) if os.path.isdir(R+d) else []):
        if '.so' in f: where.setdefault(f,d+'/'+f)
def need(p): return re.findall(r'NEEDED.*\[(.*)\]',subprocess.run(['readelf','-dW',R+p],capture_output=True,text=True).stdout)
start=['/usr/bin/'+f for f in ('android-translation-layer','dex2oat','stremio-start') if os.path.exists(R+'/usr/bin/'+f)]+[d+'/'+f for d in (N,'/usr/lib/java/dex/art/natives','/usr/lib/art','/stremio/lib') if os.path.isdir(R+d) for f in os.listdir(R+d) if '.so' in f]
for top in ('/usr/lib/gdk-pixbuf-2.0','/usr/lib/gio'):
    for d,_,fs in os.walk(R+top): start+=[(d+'/'+f)[len(R):] for f in fs if '.so' in f]
seen=set(); todo=list(start)+[where[l.split()[1]] for d in [R+'/usr/share/bionic_translation/cfg.d/'] for f in os.listdir(d) for l in open(d+f) if l.strip() and l[0]!='#' and l.split()[1] in where]; missing=set()   # and those Android's names stand for
while todo:
    p=todo.pop(); rp=os.path.realpath(R+p) if not os.path.islink(R+p) else R+os.path.normpath(os.path.join(os.path.dirname(p),os.readlink(R+p)))
    if p in seen: continue
    seen.add(p); seen.add(rp[len(R):])
    for n in need(p):
        q=where.get(n)
        if q: todo.append(q)
        else: missing.add(n)
rest=[]
for f in os.listdir(R+'/usr/lib'):
    p='/usr/lib/'+f
    if '.so' in f and p not in seen and os.path.isfile(R+p) and not os.path.islink(R+p): rest.append((os.path.getsize(R+p),p))
use=sorted(((os.path.getsize(R+p),p) for p in seen if os.path.isfile(R+p) and not os.path.islink(R+p) and p.startswith('/usr/')),reverse=True)
print('needed: %d MB'%(sum(s for s,_ in use)>>20)); [print('  %.1f %s'%(s/1e6,p)) for s,p in use[:45]]
print('not needed: %d files, %d MB'%(len(rest),sum(s for s,_ in rest)>>20)); print(' '.join('%s:%.1f'%(p[9:],s/1e6) for s,p in sorted(rest,reverse=True)[:60])); print('missing:',sorted(missing)[:30])
if '--delete' in sys.argv:
    for _,p in rest: os.remove(R+p)
    for f in os.listdir(R+'/usr/lib'):
        p=R+'/usr/lib/'+f
        if os.path.islink(p) and not os.path.exists(p): os.remove(p)
