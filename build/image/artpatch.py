# libart.so for the console, which has no compiled core image (code cannot be below 4 GB there): artpatch.py IN OUT
# - "matches the core image" is always yes: compiled apps are made without one (compile.sh)
# - classes loaded before the runtime has started get their compiled code too. Without an image those are the most used
#   ones, and a native method that has compiled code but runs without it breaks the unwinding of exceptions.
# - the compiler takes android.media and conscrypt in an app too. On a phone they belong to the system, and it leaves out an app's own; here
#   they are the layer's, and whatever uses them (View, most widgets, the players) was compiled the slow way and checked again in each run
import re,struct,subprocess,sys
b=bytearray(open(sys.argv[1],'rb').read()); w=lambda o:struct.unpack_from('<I',b,o)[0]
symbols=subprocess.run(['readelf','-W','--dyn-syms',sys.argv[1]],capture_output=True,text=True,check=True).stdout
def function(name):
    """its instructions, as places in the file"""
    at,size=re.search(r'([0-9a-f]{16}) +(\d+) FUNC .* '+name+r'\n',symbols).groups(); at=int(at,16)
    ph,n=struct.unpack_from('<Q',b,32)[0],struct.unpack_from('<H',b,56)[0]
    for k in range(n):
        t,_,off,v,_,fs,_,_=struct.unpack_from('<IIQQQQQQ',b,ph+56*k)
        if t==1 and v<=at<v+fs: return range(at-v+off,at-v+off+int(size),4)
o=function('_ZN3art16OatFileAssistant30ValidateBootClassPathChecksumsERKNS_7OatFileE')[0]
struct.pack_into('<2I',b,o,0x52800020,0xd65f03c0)   # mov w0, #1; ret
# ClassLinker::LoadClass: ldrb w0, [runtime, started_]; (one more); tbz w0, #0, ... -> nop
hits=[o for o in function('_ZN3art11ClassLinker9LoadClassEPNS_6ThreadERKNS_7DexFileERKNS_3dex8ClassDefENS_6HandleINS_6mirror5ClassEEE')
      if w(o)&0xfff8001f==0x36000000 and any(w(o-d)&0xffc0001f==0x39400000 for d in (4,8))]
assert len(hits)==1,hits
struct.pack_into('<I',b,hits[0],0xd503201f)
# ClassLinker::DefineClass: if (class_loader != nullptr && ...): ldr w0, [class_loader]; cbz w0, ... -> b ...
f=function('_ZN3art11ClassLinker11DefineClassEPNS_6ThreadEPKcmNS_6HandleINS_6mirror11ClassLoaderEEERKNS_7DexFileERKNS_3dex8ClassDefE')
hits=[o for o in f[:64] if w(o)&0xff00001f==0x34000000 and w(o-4)&0xfffffc1f==0xb9400000]
assert len(hits)==1,hits
struct.pack_into('<I',b,hits[0],0x14000000|w(hits[0])>>5&0x7ffff)
open(sys.argv[2],'wb').write(b)
