# prof2.py FROM TO N OUT: samples the app's main thread N times between two times after now, or (start-up) every 1/N s between two texts in the log; what it was in, by share of the samples
import collections,ctypes,os,re,sys,time
from names import Names
A,B,N=sys.argv[1],sys.argv[2],int(sys.argv[3]); L='/tmp/w/app.log'; c=ctypes.CDLL(None); start=not A[0].isdigit()
seen=lambda t: t.encode() in open(L,'rb').read()
if start:
    while not seen(A): time.sleep(.02)
    T0=time.time()
else: A=float(A); B=float(B); time.sleep(A)
pid=int(next(p for p in os.listdir('/proc') if p.isdigit() and b'gx-out/gx' in open(f'/proc/{p}/cmdline','rb').read() and b'qemu-aarch64-static' in open(f'/proc/{p}/cmdline','rb').read().split(b'\0')[0]))
def cpu(t):
    try: f=open(f'/proc/{pid}/task/{t}/stat').read().rsplit(')',1)[1].split(); return int(f[11])+int(f[12])
    except FileNotFoundError: return 0   # the thread has ended meanwhile
def main():   # the busy thread that is in GTK's loop, not the streaming server's
    for t in map(int,ts[:8]):
        for _ in range(6):
            s=os.path.getsize(L); c.syscall(234,pid,t,12); time.sleep(.15); b=open(L,'rb').read()[s:].decode('latin1')
            m=next(((int(x,16),int(y,16)) for f,x,y in re.findall(r'code of (\S+) at 0x([0-9a-f]+)-0x([0-9a-f]+)',open(L,'rb').read().decode('latin1')) if 'libgtk-4' in f),None)
            if any(m[0]<=int(x,16)<m[1] for x in re.findall(r' ([0-9a-f]{16})',b)): return t
    sys.exit('no thread is in GTK')
ts=sorted(os.listdir(f'/proc/{pid}/task'),key=lambda t:-cpu(t)); t=int(ts[0]) if start else main(); print('thread',t,'top',[(x,cpu(x)) for x in ts[:5]])
marks=[]
while (not seen(B) and os.path.exists(f'/proc/{pid}/task/{t}')) if start else len(marks)<N:
    s=os.path.getsize(L); c.syscall(234,pid,t,12); time.sleep(1/N if start else (B-A)/N); marks.append((s,os.path.getsize(L)))
if start: print(f'{time.time()-T0:.1f} s')
raw=open(L,'rb').read(); log=raw.decode('latin1')
name=Names(log).name
self_=collections.Counter(); inc=collections.Counter(); n=0; raws=[]
for s,e in marks:
    b=raw[s:e].decode('latin1'); pcs=[int(x,16) for x in re.findall(r'(?:gx: at|  lr|  from|  st) ([0-9a-f]{16})',b)]
    if not pcs: continue
    n+=1; ns=[name(p) for p in pcs]; ns=[x for x in ns if x]
    if ns: self_[ns[0]]+=1; raws.append(ns)
    for x in set(ns): inc[x]+=1
with open(sys.argv[4],'w') as f:
    for r in raws: f.write('\n'.join(r)+'\n--\n')
print(n,'samples'); print('ITSELF'); [print(f'{100*v/n:5.1f}% {k[:150]}') for k,v in self_.most_common(25)]
print('WITHIN'); [print(f'{100*v/n:5.1f}% {k[:150]}') for k,v in inc.most_common(130)]
