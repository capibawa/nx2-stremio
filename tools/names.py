# names of the places in a run's log ("gx: at", "from", "st"): Names(log).name(address). For prof2.py and stacks.py
import bisect,os,re,subprocess
R='/tmp/w/a64/'
def load(f):
    d=f.endswith('.odex'); p=R+'aot/tmp/o/'+os.path.basename(f) if d else R+'astage'+f
    o=subprocess.run(['nm']+([] if d else ['-D'])+['--defined-only','-n']+([] if d else ['-C'])+[p],capture_output=True,text=True).stdout
    v=[(int(l.split(None,2)[0],16),l.split(None,2)[2]) for l in o.splitlines() if len(l.split())>2]
    h=subprocess.run(['readelf','-lW',p],capture_output=True,text=True).stdout
    seg=[(int(a,16),int(b,16),int(z,16)) for a,b,z in re.findall(r'LOAD\s+0x(\w+)\s+0x(\w+)\s+0x\w+\s+0x(\w+)',h)]
    return [x for x,_ in v],v,seg
class Names:
    def __init__(self,log):
        self.maps=[(int(x,16),int(y,16),int(o,16),f) for f,x,y,o in re.findall(r'code of (\S+) at 0x([0-9a-f]+)-0x([0-9a-f]+) \(file offset (?:0x)?([0-9a-f]+)\)',log)]; self.syms={}
    def name(self,pc):
        for x,y,o,f in reversed(self.maps):
            if x<=pc<y:
                if f not in self.syms: self.syms[f]=load(f)
                k,v,seg=self.syms[f]; off=pc-x+o; va=next((b+off-a for a,b,z in seg if a<=off<a+z),off); i=bisect.bisect(k,va)-1
                n=v[i][1] if i>=0 else hex(va)
                if 'odex' in f: n=re.sub(r'\([^)]*\)','()',n); n=n.split(' ')[-1] if ' ' in n else n
                else: n=f.split('/')[-1].split('.so')[0]+':'+n[:60]
                return n
