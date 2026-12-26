# Writes a stand-in for each framework class of Android 7 (API 24, what the layer says it is) that the app names and
# the layer lacks altogether: all its public members, which say so in the log the first time (as stubs.py's do).
# usage: classes.py android-24.jar miss.txt api-impl-source-dir dropped.txt
import sys,re,os,struct,zipfile
jar,miss,src,dropf=sys.argv[1:5]
ns={}; t=open('/tmp/w/build/java/stubs.py').read(); sys.argv[1:4]=[os.devnull,src,dropf]
exec(t[:t.index('def types(d):')],ns); have=ns['classes']; drop=ns['drop']; clean=ns['clean']
PUBLIC,PROTECTED,STATIC,FINAL,INTERFACE,ABSTRACT,SYNTHETIC,ENUM=1,4,8,16,0x200,0x400,0x1000,0x4000
P=dict(V='void',Z='boolean',B='byte',S='short',C='char',I='int',J='long',F='float',D='double')
def parse(b):
    n=struct.unpack_from('>H',b,8)[0]; o=10; cp=[None]*n; i=1
    while i<n:
        t=b[o]
        if t==1: l=struct.unpack_from('>H',b,o+1)[0]; cp[i]=b[o+3:o+3+l].decode('utf8','replace'); o+=3+l
        elif t in(7,8,16,19,20): cp[i]=struct.unpack_from('>H',b,o+1)[0]; o+=3
        elif t==15: o+=4
        elif t in(5,6): cp[i]=struct.unpack_from('>q' if t==5 else '>d',b,o+1)[0]; o+=9; i+=1
        elif t in(3,4): cp[i]=struct.unpack_from('>i' if t==3 else '>f',b,o+1)[0]; o+=5
        else: o+=5
        i+=1
    fl,th,su,ni=struct.unpack_from('>4H',b,o); its=struct.unpack_from('>%dH'%ni,b,o+8); o+=8+2*ni
    out=[]
    for _ in 0,1:
        k=struct.unpack_from('>H',b,o)[0]; o+=2; L=[]
        for _ in range(k):
            f,nm,d,na=struct.unpack_from('>4H',b,o); o+=8; val=None
            for _ in range(na):
                an,al=struct.unpack_from('>HI',b,o)
                if cp[an]=='ConstantValue':
                    x=struct.unpack_from('>H',b,o+6)[0]; val=cp[x]
                    if cp[d]=='Ljava/lang/String;': val=cp[val]
                o+=6+al
            L.append((f,cp[nm],cp[d],val))
        out.append(L)
    for _ in range(struct.unpack_from('>H',b,o)[0]):   # a nested class's own flags are in InnerClasses
        an,al=struct.unpack_from('>HI',b,o+2)
        if cp[an]=='InnerClasses':
            for i in range(struct.unpack_from('>H',b,o+8)[0]):
                a,_,_,g=struct.unpack_from('>4H',b,o+10+8*i)
                if cp[cp[a]]==cp[cp[th]]: fl=g
        o+=6+al
    return fl,(cp[cp[su]] if su else None),[cp[cp[x]] for x in its],out[0],out[1]
z=zipfile.ZipFile(jar); names={n[:-6] for n in z.namelist() if n.endswith('.class')}; R={}
def real(c):
    if c not in R: R[c]=parse(z.read(c+'.class'))
    return R[c]
want=set()
SKIP={'android/widget/ResourceCursorAdapter','android/widget/SimpleCursorAdapter'}   # the layer's CursorAdapter leaves them more to do
def need(c):
    if c in SKIP or c in want or c in have or c not in names or not c.startswith('android'): return
    want.add(c); fl,su,its,_,_=real(c)
    if '$' in c: need(c.rsplit('$',1)[0])
    for x in [su,*its]:
        if x: need(x)
for l in open(miss):
    r=l.split('\t')
    if r[0]=='class': need(r[1][1:-1])
known=lambda n: n in want or n in have or not n.startswith('android')
dot=lambda n:n.replace('/','.').replace('$','.')
def types(d):
    out=[];i=0
    while i<len(d):
        a=0
        while d[i]=='[':a+=1;i+=1
        if d[i]=='L':
            j=d.index(';',i); n=d[i+1:j]; i=j+1
            if not known(n): return None
            t=dot(n)
        else: t=P[d[i]];i+=1
        out.append(t+'[]'*a)
    return out
def lit(v,d):
    if d=='Ljava/lang/String;': return '"'+''.join(c if 31<ord(c)<127 and c not in '"\\' else '\\u%04x'%ord(c) for c in v)+'"'
    if d=='Z': return 'true' if v else 'false'
    if d in 'FD': return ('Float' if d=='F' else 'Double')+'.NaN' if v!=v else ('Float' if d=='F' else 'Double')+('.POSITIVE_INFINITY' if v>0 else '.NEGATIVE_INFINITY') if v in(float('inf'),-float('inf')) else f'({P[d]}) {v!r}'
    return f'({P[d]}) {v}'+('L' if d=='J' else '')
def superctor(su,at):
    """the call of a constructor of the superclass: with the same arguments as far as they go, else with nothing in them"""
    if not su or not su.startswith('android') or not known(su): return ''
    cs=[types(m[2][1:].split(')')[0]) for m in real(su)[4] if m[1]=='<init>' and m[0]&(PUBLIC|PROTECTED)]
    if not cs or [] in cs: return ''
    cs=[c for c in cs if c is not None]; same=[c for c in cs if c==at[:len(c)]]
    if same: return 'super('+', '.join(f'a{i}' for i in range(len(max(same,key=len))))+'); '
    return 'super('+', '.join(f'({t}) '+('false' if t=='boolean' else '0' if t in P.values() else 'null') for t in min(cs,key=len))+'); '
def write(c,ind):
    fl,su,its,fs,ms=real(c); T='\t'*ind; iface=fl&INTERFACE; name=re.split(r'[/$]',c)[-1]; L=[]
    abstract='' if iface or not fl&ABSTRACT else 'abstract '
    head='public '+('static ' if ind and not iface and fl&STATIC else '')+abstract+('interface ' if iface else 'class ')+name
    if fl&ENUM: su='java/lang/Object'
    if su and su!='java/lang/Object' and known(su): head+=' extends '+dot(su)
    its=[dot(x) for x in its if known(x)]
    if its: head+=(' extends ' if iface else ' implements ')+', '.join(its)
    L.append(T+head+' {'); seen=set()
    for f,n,d,v in fs:
        if not f&(PUBLIC|PROTECTED) or f&SYNTHETIC: continue
        ty=types(d); key=f'{c}.{n}'
        if ty is None or key in drop: continue
        if v is not None: code=f'public static final {ty[0]} {n} = {lit(v,d)};'
        elif f&STATIC: code=f'public static final {ty[0]} {n} = {"new "+name+"()" if f&ENUM else "false" if d=="Z" else "0" if len(d)==1 else "null"};'
        else: code=f'public {ty[0]} {n};'
        L.append(f'{T}\t{code} // {key}')
    ctor=False
    for f,n,d,v in sorted(ms,key=lambda m:bool(m[0]&SYNTHETIC)):
        if n=='<clinit>' or not f&(PUBLIC|PROTECTED): continue
        a,ret=d[1:].split(')'); at=types(a); rt=types(ret); key=f'{c}.{n}{d}'
        if at is None or rt is None or key in drop or (n,a) in seen: continue
        seen.add((n,a)); rt=rt[0]
        args=', '.join(f'{t} a{i}' for i,t in enumerate(at)); who='public' if f&PUBLIC else 'protected'
        say=f'android.util.MissingApi.called("{key}");'
        if n=='<init>':
            if ind and not fl&STATIC and at: args=', '.join(f'{t} a{i}' for i,t in enumerate(at[1:]))
            code=f'{who} {name}({args}) {{ {superctor(su,at)}{say} }}'; ctor|=not args
        elif f&ABSTRACT: code=f'{who} abstract {rt} {n}({args});'
        else:
            val='' if rt=='void' else ' return false;' if rt=='boolean' else ' return 0;' if rt in P.values() else ' return null;'
            code=f'{who} {"static " if f&STATIC else ""}{"default " if iface and not f&STATIC else ""}{rt} {n}({args}) {{ {say}{val} }}'
        L.append(f'{T}\t{code} // {key}')
    if not iface and not ctor: L.append(f'{T}\t{name}() {{ {superctor(su,[])}}}')
    for x in sorted(want):
        if x.startswith(c+'$') and '$' not in x[len(c)+1:]: L+=write(x,ind+1)
    return L+[T+'}']
inner={}
for c in sorted(want):
    up=c.rsplit('$',1)[0]
    if '$' not in c:
        p=os.path.join(src,c+'.java'); os.makedirs(os.path.dirname(p),exist_ok=True)
        assert not os.path.exists(p),p
        open(p,'w').write('package '+os.path.dirname(c).replace('/','.')+';\n\n'+'\n'.join(write(c,0))+'\n')
    elif up in have: inner.setdefault(have[up]['path'],[]).append((have[up]['end'],c))
for p,l in inner.items():
    s=open(p).read()
    for end,c in sorted(l,reverse=True):
        body='\n'.join(write(c,1))
        # nested classes are static but in an interface, where they are so by themselves
        s=s[:end]+'\n'+body+'\n'+s[end:]
    open(p,'w').write(s)
print('stand-in classes',len(want),*sorted(x.rsplit('/',1)[1] for x in want))
