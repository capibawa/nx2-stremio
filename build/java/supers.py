# supers.py android.jar app.apk layer.jar...: framework classes that lack a supertype they have in real Android
import sys,struct,zipfile
ns={}; src=open('/tmp/w/build/java/missing.py').read(); exec(src[:src.index("if __name__")],ns)
def parse(b):
    n=struct.unpack_from('>H',b,8)[0]; o=10; cp=[None]*n; i=1
    while i<n:
        t=b[o]
        if t==1: l=struct.unpack_from('>H',b,o+1)[0]; cp[i]=b[o+3:o+3+l].decode('utf8','replace'); o+=3+l
        elif t in(7,8,16,19,20): cp[i]=struct.unpack_from('>H',b,o+1)[0]; o+=3
        elif t==15: o+=4
        elif t in(5,6): o+=9; i+=1
        else: o+=5
        i+=1
    fl,th,su,ni=struct.unpack_from('>4H',b,o); I=struct.unpack_from('>%dH'%ni,b,o+8)
    N=lambda x:'L'+cp[cp[x]]+';'
    return N(th),fl,(N(su) if su else None),[N(x) for x in I]
R={}
z=zipfile.ZipFile(sys.argv[1])
for f in z.namelist():
    if f.endswith('.class'): c=parse(z.read(f)); R[c[0]]=c[1:]
H={}; A={}
for p in sys.argv[3:]:
    for b in ns['dexes'](p):
        for c in ns['Dex'](b).classes(): H.setdefault(c[0],(c[1],c[2],c[3],c[5]))
def up(M,c,s=None):
    s=set() if s is None else s
    if c in M:
        for x in ([M[c][1]] if M[c][1] else [])+list(M[c][2]):
            if x not in s: s.add(x); up(M,x,s)
    return s
used={}
for b in ns['dexes'](sys.argv[2]):
    d=ns['Dex'](b)
    for t in d.types: used[t]=used.get(t,0)+1
    for c in d.classes():
        for x in ([c[2]] if c[2] else [])+c[3]: A.setdefault(x,set()).add(c[0])
# prints what stubs.py can add: the interfaces, and the methods of theirs that the class then still lacks
BY_HAND={'Landroid/widget/TextView;','Landroid/webkit/WebView;'}   # only for listeners they register themselves in Android
def has(c,k,s):
    """a method body on the way up the superclasses"""
    while c in H:
        if k in H[c][3] and not H[c][3][k]&0x400: return True
        c=H[c][1]
    return False
short=lambda c:c[1:-1]
for c in sorted(H):
    if c not in R or not c.startswith('Landroid') or c not in used or c in BY_HAND: continue
    gap=up(R,c)-up(H,c)-{'Ljava/lang/Object;'}
    for p in ([H[c][1]] if H[c][1] else [])+list(H[c][2]):
        if p in R and p not in BY_HAND: gap-=up(R,p)-up(H,p)
    ifs=[x for x in gap if x in H and H[x][0]&0x200 and not (x.startswith('Landroid') and not H[x][0]&1)]
    ifs=sorted(x for x in ifs if not any(x in up(H,y) for y in ifs if y!=x))
    left=sorted(x for x in gap if x not in H or not H[x][0]&0x200)
    if left: print('by hand:',c,*left,file=sys.stderr)
    if not ifs: continue
    print('iface',c,' '.join(ifs),sep='\t')
    if H[c][0]&0x200: continue
    for i in ifs:
        for t in sorted({i}|up(H,i)):
            for k,a in sorted((H[t][3] if t in H else {}).items()):
                if a&0x400 and not has(c,k,H): print('method',c,k[0]+' '+k[1],'public',sep='\t')
