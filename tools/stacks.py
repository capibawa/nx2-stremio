# build/in.sh tests 'bash test/walk.sh RUN & python3 tools/stacks.py RUN AT OUT [TIMES]; wait': AT seconds from now, where every thread of the run is, TIMES times 2 s apart
import ctypes,os,re,sys,time
from names import Names,pid
L=f'out/test/{sys.argv[1]}/log'; c=ctypes.CDLL(None); time.sleep(float(sys.argv[2])); marks=[]
pid=pid(); print(open(f'/proc/{pid}/status').read()[:400])
for k in range(int(sys.argv[4]) if len(sys.argv)>4 else 1):
    for t in sorted(map(int,os.listdir(f'/proc/{pid}/task'))):
        try: st=open(f'/proc/{pid}/task/{t}/stat').read().rsplit(')',1)[1].split()
        except OSError: continue
        s=os.path.getsize(L); c.syscall(234,pid,t,12); time.sleep(.06); marks.append((k,t,st[0],int(st[11])+int(st[12]),s,os.path.getsize(L)))
    time.sleep(2)
raw=open(L,'rb').read(); n=Names(raw.decode('latin1'))
with open(sys.argv[3],'w') as f:
    for k,t,st,cpu,s,e in marks:
        b=raw[s:e].decode('latin1'); f.write(f'== round {k} thread {t} {st} cpu {cpu} {" ".join(re.findall("in syscall ([0-9a-f]+)",b))}\n')
        for kind,x in re.findall(r'(gx: at|  lr|  from|  st) ([0-9a-f]{16})',b):
            m=n.name(int(x,16))
            if m: f.write(f'{kind.strip():7} {m[:170]}\n')
