# named.py CLASSES.JAR FILE...: rules that keep what the FILEs reach by name: the classes of CLASSES.JAR whose name is a text there (for native code and Java's
# Class.forName) or whose methods or fields are looked up (Class.getMethod...), and all methods named by a text in native code, which can look them up in any object it is
# given. A FILE is a library, a text, or an archive with either or with Java's compiled code
import re,struct,sys,zipfile
core={n[:-6] for n in zipfile.ZipFile(sys.argv[1]).namelist() if n.endswith('.class')}; found=set(); native=set(); methods=set()
def uleb(b,p):
    v=s=0
    while True:
        c=b[p]; p+=1; v|=(c&127)<<s; s+=7
        if c<128: return v,p
def java(b):   # a dex file
    texts,at,types,to,_,_,_,_,calls,mo,classes,co=struct.unpack_from('<12I',b,56)
    def text(i): p=uleb(b,struct.unpack_from('<I',b,at+4*i)[0])[1]; return b[p:b.index(0,p)].decode('latin-1')
    names=[text(i) for i in range(texts)]; kinds=[names[i] for i in struct.unpack_from(f'<{types}I',b,to)]
    found.update(n.replace('.','/') for n in names)   # but for the types it uses, which are Lthis/One;
    lookup=set()
    for i in range(calls):
        kind,_,name=struct.unpack_from('<HHI',b,mo+8*i); methods.add(names[name])
        if kinds[kind]=='Ljava/lang/Class;' and re.fullmatch('get(Declared)?(Method|Field|Constructor)s?',names[name]): lookup.add(i)
    for i in range(classes):
        p,=struct.unpack_from('<I',b,co+32*i+24); count=[]
        if not p: continue
        for _ in range(4): n,p=uleb(b,p); count.append(n)
        for _ in range(2*(count[0]+count[1])): p=uleb(b,p)[1]
        for _ in range(count[2]+count[3]):
            p=uleb(b,uleb(b,p)[1])[1]; code,p=uleb(b,p)
            if not code: continue
            w=struct.unpack_from('<%dH'%struct.unpack_from('<I',b,code+12),b,code+16); pairs=list(zip(w,w[1:]))
            if any(x&255 in (0x6e,0x74) and y in lookup for x,y in pairs): found.update(kinds[y][1:-1] for x,y in pairs if x&255==0x1c and y<types)   # const-class
def look(name,data):
    if data[:4]==b'PK\3\4':
        z=zipfile.ZipFile(name)
        for n in z.namelist():
            if re.search(r'(\.dex|\.so|\.properties|META-INF/services/.*)$',n): look(n,z.read(n))
    elif data[:4]==b'dex\n': java(data)
    else:
        if data[:4]==b'\x7fELF': native.update(t.decode() for t in re.findall(rb'(?<=\0)[A-Za-z_]\w+(?=\0)',data))
        found.update(t.decode().replace('.','/') for t in re.findall(rb'(?<![\w$./])L?((?:[a-z]\w*[./])+[A-Z][\w$]*)',data))
for f in sys.argv[2:]: look(f,open(f,'rb').read())
for n in sorted(core&found): print(f"-keep class {n.replace('/','.')} {{ *; }}")
for n in sorted(native&methods): print(f'-keepclassmembers class * {{ *** {n}(...); }}')
