# libart.so for the tests, with room for 8000 references in place of 51200, strong and weak each: fewrefs.py FILE
# When the native side of the layer keeps something for each view, the runtime ends the app after some 17 minutes on the way through its
# pages. With this it does within a walk.
import os,re,struct,subprocess,sys
p=sys.argv[1]; b=bytearray(open(p,'rb').read())
symbols=subprocess.run(['readelf','-W','--dyn-syms',p],capture_output=True,text=True,check=True).stdout
at,n=re.search(r'([0-9a-f]{16}) +(\d+) FUNC .* _ZN3art9JavaVMExtC1E',symbols).groups(); at=int(at,16)   # the first segment: file offset = address
hits=[o for o in range(at,at+int(n),4) if struct.unpack_from('<I',b,o)[0]==0xd2990001]   # mov x1, #51200
assert len(hits)==2,hits
for o in hits: struct.pack_into('<I',b,o,0xd2800001|8000<<5)
os.unlink(p); open(p,'wb').write(b)   # a hard link to the console's
