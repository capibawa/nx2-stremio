# layer.py: the layer's C code for ARM64, into atlb/b, by the commands that meson wrote there for x86 (java/build.sh)
import json,os,re,shlex,subprocess,sys
from concurrent.futures import ThreadPoolExecutor
TOP=os.getcwd(); W=TOP+'/atlb'; B=W+'/b'

def here(argument):   # with its paths as they are outside of the container
    return re.sub('^(-I|-L|)/(usr|tmp/s)/',lambda m: m[1]+{'usr':TOP+'/a64/atldev/usr/','tmp/s':W+'/'}[m[2]],argument)

def cc(arguments):   # the protector as Alpine's compiler has it by itself
    r=subprocess.run(['bash',TOP+'/build/cc64.sh','-O2','-std=gnu2x','-fstack-protector-strong',f'-ffile-prefix-map={TOP}=/tmp/w',*arguments],cwd=B,stderr=subprocess.PIPE,text=True)
    if r.stderr: print(r.stderr,file=sys.stderr)
    return r.returncode==0

X86={'-mfpmath=sse','-msse','-msse2','-O0','-fdiagnostics-color=always'}
commands=[[f'-I{W}/gx']+[here(a) for a in shlex.split(c['command'])[1:] if a not in X86] for c in json.load(open(B+'/compile_commands.json'))]
with ThreadPoolExecutor() as pool:
    if not all(list(pool.map(cc,commands))): sys.exit('the layer does not compile')

ninja=open(B+'/build.ninja').read()
def link(out,*arguments):
    if not cc(['-o',out,*arguments]): sys.exit(out+' cannot be linked')
for out,source in ('libgxhost.so','../gx/guest/gxhost.c'),('libOpenSLES.so.1','../src/libandroid/opensles.c'): link(out,'-Wall','-shared','-fPIC','-Wl,-soname,'+out,source)
for out in 'libandroid.so.0','libtranslation_layer_main.so','android-translation-layer':
    m=re.search(rf'^build {re.escape(out)}: \S+ (.*?)\n((?: .*\n)+)',ninja,re.M)
    objects=[o for o in m[1].split('|')[0].split() if o.endswith('.o')]
    libraries=[here(a) for a in shlex.split(re.search('LINK_ARGS = (.*)',m[2])[1].replace('$$','$')) if not re.search('webkit|javascriptcore|soup',a)]
    link(out,*objects,*libraries,*(['-lwebp'] if 'layer_main' in out else []),'-L.','-lgxhost')
print('compiled:',len(commands),'files')
