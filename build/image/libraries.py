# libraries.py IMAGE APP: into IMAGE/usr/lib, the libraries that the programs in IMAGE need, and those which Android's names stand for in the app's own ones
# (APP/lib): image/usr/lib has links for these. They are Alpine's, but for those that are in IMAGE already. Each is there once, under the name that others ask for
import glob,os,re,shutil,subprocess,sys
image,app=sys.argv[1:]; ALPINE='/arm64/image/usr/lib/'; HERE=image+'/usr/lib/'
# Nothing calls these: the console draws without EGL and GL, and only a desktop has printing, X11, passwords, GStreamer, pictures decoded by helper programs, settings,
# ALSA, mounted disks, compressed fonts... So they are empty: they have just the names that others want of them, to be loaded.
# A function that is called all the same says so in the log and returns 0
EMPTY='''libEGL.so.1 libGL.so.1 libGLESv2.so.2 libcups.so.2 libglycin-2.so.0 libharfbuzz-subset.so.0 libcairo-script-interpreter.so.2
libtiff.so.6 libgstplay-1.0.so.0 libgstvideo-1.0.so.0 libgstreamer-1.0.so.0 libgstgl-1.0.so.0 libgstallocators-1.0.so.0
libX11.so.6 libXext.so.6 libXrender.so.1 libXi.so.6 libXcursor.so.1 libXdamage.so.1 libXfixes.so.3 libXrandr.so.2 libXinerama.so.1 libxcb.so.1 libxcb-render.so.0 libxcb-shm.so.0
libcrypto.so.3 liblzma.so.5 libbz2.so.1 libbrotlidec.so.1 libgraphite2.so.3'''.split()
GONE='''static const char mark[] __attribute__((used)) = "empty library called:";   // also where nothing can be: release/licences.py looks for it
static long gone(const char *name)
{
	register long x8 __asm__("x8") = 64 /* write */, x0 __asm__("x0") = 2, x1 __asm__("x1") = (long)name, x2 __asm__("x2") = 0;
	while (name[x2]) x2++;
	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
	return 0;
}
'''
def readelf(option,files): return subprocess.run(['llvm-readelf','-W',option,*files],stdout=subprocess.PIPE,text=True,check=True).stdout
def symbols(files):   # (name, kind, whether it is in the file, size, whether it can do without)
    return [(p[7].split('@')[0],p[3],p[6]!='UND',int(p[2],0),p[4]=='WEAK') for p in map(str.split,readelf('--dyn-syms',files).splitlines()) if len(p)>=8 and p[0][:-1].isdigit()]
def needs(files): return re.findall(r'NEEDED.*\[(.*)\]',readelf('-d',files))

links=[f for f in glob.glob(HERE+'*.so') if os.path.islink(f)]   # Android's names of the system's libraries
todo=glob.glob(image+'/usr/bin/*')+[f for f in glob.glob(image+'/usr/lib/**/*.so*',recursive=True) if f not in links]; here={os.path.basename(f) for f in todo}; ours=list(todo); empty=set(); at={}
names=needs(todo)+[os.path.basename(os.readlink(f)) for f in links]+['libGL.so.1']   # libepoxy asks for the last while it runs
while names:
    n=names.pop()
    if n in here or n.startswith('libc.musl'): continue   # the loader is the C library, too
    here.add(n)
    if n in EMPTY: empty.add(n); continue
    real=os.path.realpath(ALPINE+n)
    if real in at: os.symlink(at[real],HERE+n); continue   # one library with two names is loaded once
    at[real]=n; shutil.copy2(real,HERE+n); ours.append(HERE+n); names+=needs([real])
assert empty==set(EMPTY),set(EMPTY)-empty
wanted={n for n,_,has,*_ in symbols(ours+glob.glob(app+'/lib/*.so')) if not has}-{n for n,_,has,*_ in symbols(ours) if has}|{'eglGetProcAddress'}
for lib in sorted(empty):
    has=sorted({n:(kind,size) for n,kind,has,size,_ in symbols([ALPINE+lib]) if has and n in wanted}.items())
    code=GONE+''.join(f'char {n}[{size}] __attribute__((aligned(16)));\n' if kind=='OBJECT' else f'long {n}(void) {{ return gone("empty library called: {lib} {n}\\n"); }}\n' for n,(kind,size) in has)
    subprocess.run(['clang','--target=aarch64-alpine-linux-musl','-O1','-w','-shared','-fPIC','-nostdlib','-fno-builtin','-fuse-ld=lld','-Wl,-soname,'+lib,'-x','c','-','-o',HERE+lib],input=code,text=True,check=True)
    print('empty:',lib,len(has))
# An app's library gets the layer's bionic_name for a name, if there is one, and NAME for NAME64 (bionic_translation/linker/linker.c). Crashlytics, which reports crashes to Stremio, does without the rest
there={name for n,_,has,*_ in symbols([*ours,*(HERE+n for n in empty),*glob.glob(app+'/lib/*.so'),glob.glob(ALPINE+'../../lib/ld-musl-*')[0]]) if has for b in (n,n.removeprefix('bionic_')) for name in (b,b+'64')}
nowhere={n for n,_,has,_,weak in symbols(ours+[f for f in glob.glob(app+'/lib/*.so') if 'crashlytics' not in f]) if not has and not weak}-there
assert not nowhere,f'no library has {nowhere}, so what needs them would not start'
print('Alpine:',*sorted(at.values()))
