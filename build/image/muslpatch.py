# musl's pthread_create says MAP_NORESERVE when it reserves a stack, so that gx tells it from a library's
# place (gmem.c, find_free_anonymous): code has a small window of its own on the console.  muslpatch.py ld-musl.so
import re,subprocess,sys
p=sys.argv[1]; b=bytearray(open(p,'rb').read())
m=re.search(r'([0-9a-f]{16})\s+(\d+) FUNC.*\bpthread_create\n',subprocess.run(['readelf','-Ws','--dyn-syms',p],capture_output=True,text=True).stdout)
at,n=int(m[1],16),int(m[2]); w=lambda o:int.from_bytes(b[o:o+4],'little')   # the first segment: file offset = address
# mov w3, #0x22 (private, anonymous), then before the next call: mov w2, #0 (no access)
hits=[]
for o in range(at,at+n,4):
    if w(o)==0x52800443:
        q=o+4
        while w(q)>>26!=0x25: q+=4
        if any(w(x)==0x52800002 for x in range(o,q,4)): hits.append(o)
assert len(hits)==1,hits
b[hits[0]:hits[0]+4]=(0x52800003|0x4022<<5).to_bytes(4,'little'); open(p,'wb').write(b); print('musl: stacks marked at',hex(hits[0]))
