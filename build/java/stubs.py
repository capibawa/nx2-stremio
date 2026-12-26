# Writes a stand-in for each framework method the app calls which the layer lacks (miss.txt, from missing.py):
# it says so in the log the first time and returns 0, false or null.
# usage: stubs.py miss.txt api-impl-source-dir dropped.txt
import sys,re,os,collections
miss,src,dropf=sys.argv[1:4]
drop=set(open(dropf).read().split('\n')) if os.path.exists(dropf) else set()
P=dict(V='void',Z='boolean',B='byte',S='short',C='char',I='int',J='long',F='float',D='double')
names=collections.defaultdict(list); classes={}
def clean(s):   # comments, strings blanked, same length
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',lambda m:re.sub(r'[^\n]',' ',m.group()),s,flags=re.S)
def scan(path,pkg):
    s=open(path).read(); c=clean(s)
    st=[]; found=None   # the open braces, each with the class it began; the class whose brace comes next
    for m in re.finditer(r'(?<![\w.@])(class|interface|enum)\s+(\w+)|[{}]|@interface\s+(\w+)',c):
        t=m.group()
        if t=='{': st.append(found); found=None
        elif t=='}':
            x=st.pop()
            if x: classes[x[0]]=dict(path=path,end=m.start(),kind=x[1],gen=x[2],head=x[3])
        else:
            n=m.group(2) or m.group(3); outer=[x[0] for x in st if x]
            head=c[m.end():c.index('{',m.end())] if '{' in c[m.end():] else ''
            found=((outer[-1]+'$' if outer else pkg+'/')+n, m.group(1) or 'ann', head, c.find('{',m.end()))
for r,_,fs in os.walk(src):
    for f in fs:
        if f.endswith('.java'): scan(os.path.join(r,f),os.path.relpath(r,src))
def types(d):
    out=[];i=0
    while i<len(d):
        a=0
        while d[i]=='[':a+=1;i+=1
        if d[i]=='L':
            j=d.index(';',i); n=d[i+1:j]; i=j+1
            if n.startswith('android') and n not in classes: return None
            t=n.replace('/','.').replace('$','.')
        else: t=P[d[i]];i+=1
        out.append(t+'[]'*a)
    return out
prot=set(re.findall(r'protected\s+[\w.<>\[\]]+\s+(\w+)\(',''.join(open(os.path.join(r,f)).read() for r,_,fs in os.walk(src) for f in fs if f.endswith('.java'))))
ctor=collections.defaultdict(bool)
ifaces=collections.defaultdict(list); add=collections.defaultdict(dict); skip=collections.Counter()
for l in open(miss):
    r=l.rstrip('\n').split('\t')
    if r[0]=='iface':   # an interface it has in Android
        k=classes.get(r[1][1:-1])
        if not k: skip['class not in the layer']+=1; continue
        its=', '.join(x[1:-1].replace('/','.').replace('$','.') for x in r[2].split(' '))
        word='extends' if k['kind']=='interface' else 'implements'
        ifaces[k['path']].append((k['head'],(', ' if re.search(r'\b'+word+r'\b',re.sub(r'<[^<>]*>','',k['gen'])) else f' {word} ')+its+' '))
        continue
    if r[0]!='method': continue
    who=r[1][1:-1]; name,sig=r[2].split(' ',1); static=sig.endswith(' static'); sig=sig.split(' ')[0]
    if who not in classes: skip['class not in the layer']+=1; continue
    key=f'{who}.{name}{sig}'
    if key in drop: skip['dropped']+=1; continue
    a,ret=sig[1:].split(')'); at=types(a); rt=types(ret)
    if at is None or rt is None: skip['type not in the layer']+=1; continue
    k=classes[who]
    if k['kind']=='ann': continue
    args=', '.join(f'{t} a{i}' for i,t in enumerate(at)); rt=rt[0]
    say=f'android.util.MissingApi.called("{key}");'
    val='' if rt=='void' else ' return false;' if rt=='boolean' else ' return null;' if rt[0].islower() is False or '.' in rt or rt.endswith(']') else ' return 0;'
    if name=='<init>':
        c=who.split("/")[-1].split("$")[-1]; code=f'public {c}({args}) {{ {say} }}'
        # a class without a constructor loses the one Java gave it
        body=clean(open(k['path']).read())
        if at and not ctor[who] and not re.search(r'(public|protected|private|\n\s*)\s*'+c+r'\s*\([^;{]*\{',body): code+=f' public {c}() {{}}'
        ctor[who]=True
    else: code=f'{"protected" if name in prot and k["kind"]!="interface" and r[3:]!=["public"] else "public"} {"static " if static else "default " if k["kind"]=="interface" else ""}{rt} {name}({args}) {{ {say}{val} }}'
    add[k['path']][key]=(k['end'],code)
n=0;idx=[]
for p in set(add)|set(ifaces):
    d=add.get(p,{}); s=open(p).read()
    for key,(end,code) in sorted([*d.items(),*((None,x) for x in ifaces.get(p,()))],key=lambda x:-x[1][0]):
        if key is None: s=s[:end].rstrip(' ')+code+s[end:]; n+=1; continue
        ls=s.rfind('\n',0,end)+1
        at=ls if s[ls:end].strip()=='' else end
        s=s[:at]+'\t'+code+' // '+key+'\n'+s[at:]; n+=1
    open(p,'w').write(s)
print('stand-ins',n,dict(skip))
