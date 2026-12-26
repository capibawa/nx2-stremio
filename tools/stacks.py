# stacks.py AT OUT [TIMES]: AT seconds from now, where every thread of the run (LANE) is, TIMES times 2 s apart
import ctypes,os,re,subprocess,sys,time
from names import Names
lane=os.environ.get('LANE',''); L=f'/tmp/w/app{lane}.log'; c=ctypes.CDLL(None); time.sleep(float(sys.argv[1])); marks=[]
# by the container: a process whose first thread has ended shows no command line
pid=int(next(l.split()[0] for l in subprocess.run(['docker','top','stremio-run'+lane,'-o','pid,comm'],capture_output=True,text=True).stdout.splitlines() if l.split()[1].startswith('qemu')))
print(open(f'/proc/{pid}/status').read()[:400])
for k in range(int(sys.argv[3]) if len(sys.argv)>3 else 1):
    for t in sorted(map(int,os.listdir(f'/proc/{pid}/task'))):
        try: st=open(f'/proc/{pid}/task/{t}/stat').read().rsplit(')',1)[1].split()
        except OSError: continue
        s=os.path.getsize(L); c.syscall(234,pid,t,12); time.sleep(.06); marks.append((k,t,st[0],int(st[11])+int(st[12]),s,os.path.getsize(L)))
    time.sleep(2)
raw=open(L,'rb').read(); n=Names(raw.decode('latin1'))
with open(sys.argv[2],'w') as f:
    for k,t,st,cpu,s,e in marks:
        b=raw[s:e].decode('latin1'); f.write(f'== round {k} thread {t} {st} cpu {cpu} {" ".join(re.findall("in syscall ([0-9a-f]+)",b))}\n')
        for kind,x in re.findall(r'(gx: at|  lr|  from|  st) ([0-9a-f]{16})',b):
            m=n.name(int(x,16))
            if m: f.write(f'{kind.strip():7} {m[:170]}\n')
