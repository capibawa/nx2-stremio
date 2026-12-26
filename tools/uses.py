# uses.py APK REGEX: the methods of any class that use a text the pattern matches
import re,struct,sys,zipfile
def uleb(b,p):
    v=s=0
    while True:
        c=b[p]; p+=1; v|=(c&127)<<s; s+=7
        if c<128: return v,p
z=zipfile.ZipFile(sys.argv[1])
for n in z.namelist():
    if not re.fullmatch(r'classes\d*\.dex',n): continue
    b=z.read(n); u=lambda p:struct.unpack_from('<I',b,p)[0]
    so,to,mo,cn,co=u(60),u(68),u(92),u(96),u(100)
    def text(i):
        p=uleb(b,u(so+4*i))[1]; return b[p:b.index(0,p)].decode('utf8','replace')
    kind=lambda i:text(u(to+4*i))
    def method(i):
        c,p,m=struct.unpack_from('<HHI',b,mo+8*i); return kind(c)+'.'+text(m)
    want={i:text(i) for i in range(u(56)) if re.search(sys.argv[2],text(i))}
    for i in range(cn):
        p=u(co+32*i+24)
        if not p: continue
        c=[0]*4
        for k in range(4): c[k],p=uleb(b,p)
        for k in range(c[0]+c[1]):
            _,p=uleb(b,p); _,p=uleb(b,p)
        for part in (c[2],c[3]):
            at=0
            for k in range(part):
                d,p=uleb(b,p); at+=d; _,p=uleb(b,p); code,p=uleb(b,p)
                if not code: continue
                w=struct.unpack_from('<%dH'%u(code+12),b,code+16)
                for x in range(len(w)-2):
                    i2=w[x+1] if w[x]&255==0x1a else w[x+1]|w[x+2]<<16 if w[x]&255==0x1b else -1
                    if i2 in want: print(n,method(at),repr(want[i2])[:150])
