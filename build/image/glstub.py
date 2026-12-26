# glstub.py IMAGE: empty libraries in IMAGE/usr/lib in place of EGL, GL and what only a desktop uses (printing, X11, passwords,
# GStreamer, pictures decoded by helper programs, the desktop's settings and speech, ALSA, checksums dex2oat does not make, compressed fonts and symbol tables, dex code put in another order...): each has just the names that the other libraries want of it, so that they load. used.py then deletes what only
# the real ones needed. Nothing should call them; a function that is called all the same says so in the log and returns 0
import glob,os,re,subprocess,sys
S=sys.argv[1]; L=S+'/usr/lib/'
UNUSED='''libcups.so.2 libsecret-1.so.0 libglycin-2.so.0 libharfbuzz-subset.so.0 libcairo-script-interpreter.so.2 libvulkan.so.1 libtiff.so.6
libgstplay-1.0.so.0 libgstvideo-1.0.so.0 libgstreamer-1.0.so.0 libgstgl-1.0.so.0 libgstallocators-1.0.so.0
libX11.so.6 libXext.so.6 libXrender.so.1 libXi.so.6 libXcursor.so.1 libXdamage.so.1 libXfixes.so.3 libXrandr.so.2 libXinerama.so.1
libxcb.so.1 libxcb-render.so.0 libxcb-shm.so.0
libportal.so.1 libgudev-1.0.so.0 libspeechd.so.2 libasound.so.2 libgtk4-layer-shell.so.0 libcrypto.so.3
libelf.so.1 liblzma.so.5 libbz2.so.1 libbrotlidec.so.1 libgraphite2.so.3 art/libart-dexlayout.so'''.split()
def symbols(files):
    out=subprocess.run(['llvm-readelf','-W','--dyn-syms',*files],stdout=subprocess.PIPE,text=True,check=True).stdout
    return [(p[7].split('@')[0],p[3],p[6]!='UND',int(p[2],0)) for p in map(str.split,out.splitlines()) if len(p)>=8 and p[0][:-1].isdigit()]
def make(lib,functions,data={}):
    code='''static const char *gone(const char *name)
{
	register long x8 __asm__("x8") = 64 /* write */, x0 __asm__("x0") = 2, x1 __asm__("x1") = (long)name, x2 __asm__("x2") = 0;
	while (name[x2]) x2++;
	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
	return 0;
}
'''
    code+=''.join(f'long {n}(void) {{ return (long)gone("empty library called: {lib} {n}\\n"); }}\n' for n in sorted(functions))
    code+=''.join(f'char {n}[{size}] __attribute__((aligned(16)));\n' for n,size in sorted(data.items()))
    subprocess.run(['clang','--target=aarch64-alpine-linux-musl','-O1','-w','-shared','-fPIC','-nostdlib','-fno-builtin','-fuse-ld=lld','-Wl,-soname,'+os.path.basename(lib),'-x','c','-','-o',L+lib],input=code,text=True,check=True)
gone={os.path.realpath(L+n) for n in UNUSED}
others=[f for f in glob.glob(S+'/usr/lib/**/*.so*',recursive=True)+glob.glob(S+'/stremio/lib/*.so')+[S+'/usr/bin/'+f for f in ('android-translation-layer','stremio-start','dex2oat')] if not os.path.islink(f) and os.path.realpath(f) not in gone]
all_=symbols(others); wanted={n for n,_,here,_ in all_ if not here}
gl={n for n in wanted if re.match(r'(egl|gl|glX)[A-Z]',n)}|{'eglGetProcAddress'}; egl={n for n in gl if n.startswith('egl')}
for lib,names in ('libEGL.so.1',egl),('libGL.so.1',gl-egl),('libGLESv2.so.2',gl-egl): make(lib,names)
wanted-={n for n,_,here,_ in symbols([f for f in others if '/stremio/' not in f]) if here}   # libgtk4-layer-shell stands in front of some of libwayland-client's functions
for lib in UNUSED:
    has=[s for s in symbols([L+lib]) if s[2] and s[0] in wanted]
    for f in {os.path.realpath(L+lib),L+lib}: os.remove(f)
    make(lib,{n for n,kind,_,_ in has if kind in ('FUNC','IFUNC')},{n:size for n,kind,_,size in has if kind=='OBJECT'})
