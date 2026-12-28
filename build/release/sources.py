# sources.py INSTALLED IMAGE OUT: the source, for the archive beside a release (GPL-2 3, LGPL-2.1 4 and 6), of what this repository does not have itself:
# what build/downloads.sh fetches, and Alpine's packages (apk's database INSTALLED) in the folder IMAGE whose licence asks for it, with Alpine's build instructions
import hashlib,os,re,subprocess,sys
import licences
installed,image,out=sys.argv[1:]
FREE={'lz4','xz'}               # their libraries are BSD and 0BSD, only their programs GPL

def asks(p):
    return p['o'] not in FREE and all(re.search(r'GPL|MPL',one) for one in p['L'].split(' OR '))

def save(path,data,digest=None):
    if digest and hashlib.sha512(data).hexdigest()!=digest: sys.exit(f'{path}: not the file that Alpine used')
    os.makedirs(os.path.dirname(path),exist_ok=True); open(path,'wb').write(data)

os.makedirs(out,exist_ok=True)
subprocess.run(['bash','-o','pipefail','-c','git -C out/gx/linux archive --prefix=lkl-linux/ HEAD | xz -T0 > "$0/lkl-linux.tar.xz"',out],check=True); print('lkl-linux',flush=True)
save(f'{out}/wolfssl.tar.gz',open('out/downloads/wolfssl.tar.gz','rb').read())
for origin,p in sorted({p['o']:p for p in licences.shipped(installed,image) if asks(p)}.items()):
    script,sources=licences.recipe(p); save(f'{out}/alpine/{origin}/APKBUILD',script)
    for name,url,digest in sources:
        for at in ([] if '/alpinelinux/aports/' in url else [f'https://distfiles.alpinelinux.org/distfiles/{branch}/{name}' for branch in ('edge','v3.24')])+[url]:   # Alpine's own copy, which edge does not keep for long, or where it came from
            try: data=licences.fetch(at); break
            except subprocess.CalledProcessError: data=None
        if data is None: sys.exit(f'{origin}: {name} is nowhere')
        save(f'{out}/alpine/{origin}/{name}',data,digest)
    print(origin,len(sources),flush=True)
