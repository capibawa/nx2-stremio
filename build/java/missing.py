# every framework method, field and class the app's code names which the layer has not
# usage: python3 -I missing.py app.apk boot.jar...  (lines: count-of-callers kind owner name proto  <- first callers)
import sys,zipfile,struct,re,collections
def dexes(p):
    z=zipfile.ZipFile(p)
    for n in sorted(z.namelist()):
        if re.fullmatch(r'classes\d*\.dex',n): yield z.read(n)
def uleb(b,o):
    r=s=0
    while 1:
        c=b[o];o+=1;r|=(c&127)<<s;s+=7
        if c<128:return r,o
class Dex:
    def __init__(s,b):
        s.b=b;I=lambda o:struct.unpack_from('<I',b,o)[0]
        h=struct.unpack_from('<20I',b,32); # file_size..
        (s.ss,s.so,s.ts,s.to,s.ps,s.po,s.fs,s.fo,s.ms,s.mo,s.cs,s.co)=struct.unpack_from('<12I',b,56)
        s.strs=[None]*s.ss
        s.types=[s.st(I(s.to+4*i)) for i in range(s.ts)]
        s.protos=[]
        for i in range(s.ps):
            sh,r,p=struct.unpack_from('<III',b,s.po+12*i)
            a=''
            if p:
                n=I(p); a=''.join(s.types[struct.unpack_from('<H',b,p+4+2*k)[0]] for k in range(n))
            s.protos.append('(%s)%s'%(a,s.types[r]))
        s.fields=[(s.types[c],s.st(n),s.types[t]) for c,t,n in struct.iter_unpack('<HHI',b[s.fo:s.fo+8*s.fs])]
        s.methods=[(s.types[c],s.st(n),s.protos[p]) for c,p,n in struct.iter_unpack('<HHI',b[s.mo:s.mo+8*s.ms])]
    def st(s,i):
        if s.strs[i] is None:
            o=struct.unpack_from('<I',s.b,s.so+4*i)[0]; _,o=uleb(s.b,o); e=s.b.index(0,o); s.strs[i]=s.b[o:e].decode('utf8','replace')
        return s.strs[i]
    def classes(s):
        for i in range(s.cs):
            c,fl,sup,ifs,_,_,cd,_=struct.unpack_from('<8I',s.b,s.co+32*i)
            I=[]
            if ifs:
                n=struct.unpack_from('<I',s.b,ifs)[0]; I=[s.types[struct.unpack_from('<H',s.b,ifs+4+2*k)[0]] for k in range(n)]
            F=set();M={};code=[]
            if cd:
                o=cd;n=[]
                for _ in range(4): v,o=uleb(s.b,o);n.append(v)
                for q in n[:2]:
                    x=0
                    for _ in range(q): d,o=uleb(s.b,o);x+=d;_a,o=uleb(s.b,o);F.add(s.fields[x][1:])
                for q in n[2:]:
                    x=0
                    for _ in range(q):
                        d,o=uleb(s.b,o);x+=d;a,o=uleb(s.b,o);co,o=uleb(s.b,o);M[s.methods[x][1:]]=a
                        if co: code.append((x,co))
            yield s.types[c],fl,(None if sup==0xffffffff else s.types[sup]),I,F,M,code
W=[1]*256
for r,n in (((0x02,),2),((0x03,),3),((0x05,),2),((0x06,),3),((0x08,),2),((0x09,),3),((0x13,),2),((0x14,),3),((0x15,0x16),2),((0x17,),3),((0x18,),5),((0x19,0x1a),2),((0x1b,),3),((0x1c,),2),((0x1f,0x20,0x22,0x23),2),((0x24,0x25,0x26),3),((0x29,),2),((0x2a,0x2b,0x2c),3)):
    for k in r: W[k]=n
for k in range(0x2d,0x3e): W[k]=2
for k in range(0x44,0x6e): W[k]=2
for k in range(0x6e,0x79): W[k]=3
for k in range(0x90,0xb0): W[k]=2
for k in range(0xd0,0xe3): W[k]=2
W[0xfa]=W[0xfb]=4;W[0xfc]=W[0xfd]=3;W[0xfe]=W[0xff]=2
def refs(b,co):
    n=struct.unpack_from('<I',b,co+12)[0]; c=struct.unpack_from('<%dH'%n,b,co+16); i=0
    while i<n:
        w=c[i];op=w&255
        if op==0 and w:
            if w==0x100:i+=4+2*c[i+1]
            elif w==0x200:i+=2+4*c[i+1]
            else:i+=4+(c[i+1]*(c[i+2]|c[i+3]<<16)+1)//2
            continue
        if 0x6e<=op<=0x72 or 0x74<=op<=0x78: yield 'M',c[i+1],op
        elif 0x52<=op<=0x6d: yield 'F',c[i+1],op
        elif op in(0x1c,0x1f,0x20,0x22,0x23): yield 'T',c[i+1],op   # const-class, check-cast, instance-of, new-instance, new-array
        i+=W[op]
if __name__=='__main__':
    H={};boot=set();app=[]
    for p in sys.argv[2:]:
        for b in dexes(p):
            for c in Dex(b).classes():
                if c[0] not in H: H[c[0]]=c[1:6]; boot.add(c[0])
    for b in dexes(sys.argv[1]):
        d=Dex(b); cl=list(d.classes()); app.append((d,cl))
        for c in cl: H.setdefault(c[0],c[1:6])
    def look(c,key,idx,seen):
        """found, or the first framework class on the way up"""
        if c in seen: return None
        seen.add(c)
        if c not in H: return ('noclass',c)
        fl,sup,ifs,F,M=H[c]
        if key in (F if idx=='F' else M): return True
        first=None
        for s in ([sup] if sup else [])+ifs:
            r=look(s,key,idx,seen)
            if r is True: return True
            if r and (first is None or r[0]=='noclass'): first=r
        if c in boot: return ('nomember',c) if not first or first[0]!='noclass' else first
        return first
    out=collections.defaultdict(list);memo={}
    for d,cl in app:
        for c in cl:
            if c[0] in boot: continue
            for t in [c[2],*c[3]]:
                if t and t not in H: out[('class',t,'','extends')].append(c[0]+'.')
            for mi,co in c[6]:
                for k,x,op in refs(d.b,co):
                    if k=='T':
                        t=d.types[x].lstrip('[')
                        if t not in H and t[0]=='L': out[('class',t,'','new')].append(c[0]+'.'+d.methods[mi][1])
                        continue
                    o,n,pr=(d.methods if k=='M' else d.fields)[x]
                    if o[0]=='[': continue
                    q=(k,o,n,pr)
                    if q not in memo:
                        memo[q]=look(o,(n,pr),k,set())
                    r=memo[q]
                    if r is not True:
                        who=r[1] if r else o
                        out[(('class' if r and r[0]=='noclass' else 'method' if k=='M' else 'field'),who,n,pr+(' static' if op in(0x71,0x77) or 0x60<=op<=0x6d else ''))].append(c[0]+'.'+d.methods[mi][1])
    for k,v in sorted(out.items(),key=lambda x:(x[0][0],x[0][1],x[0][2])): print(k[0],k[1],k[2]+' '+k[3],'<-',len(set(v)),' '.join(sorted(set(v))),sep='\t')
