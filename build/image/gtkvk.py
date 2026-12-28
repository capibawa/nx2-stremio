# gtkvk.py LIBGTK: zeros in place of GTK's shaders for Vulkan (1.7 MB), whose library is an empty one here (libraries.py)
import subprocess,sys,tempfile
f=sys.argv[1]; b=new=open(f,'rb').read(); t=tempfile.NamedTemporaryFile()
subprocess.run(['llvm-objcopy','-O','binary','--only-section=.gresource.gsk',f,t.name],check=True)
gresource=lambda *a:subprocess.run(['gresource',*a],stdout=subprocess.PIPE,check=True).stdout
for n in gresource('list',t.name).decode().split():
    if n.endswith('.spv'): d=gresource('extract',t.name,n); assert d in b,n; new=new.replace(d,bytes(len(d)))
open(f,'wb').write(new)
