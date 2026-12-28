# sources.py INSTALLED IMAGE OUT: the source, for the archive beside a release (GPL-2 3, LGPL-2.1 4 and 6), of what our patches and scripts do not carry themselves:
# the projects we changed, at the versions that build/sources.sh and build/downloads.sh use, and Alpine's packages (apk's database INSTALLED) in the folder IMAGE whose licence asks for it, with Alpine's build instructions
import hashlib,os,re,subprocess,sys
import licences
installed,image,out=sys.argv[1:]
FREE={'lz4','xz'}               # their libraries are BSD and 0BSD, only their programs GPL
OURS={'android-translation-layer','art_standalone'}   # UPSTREAM
# what Alpine's packages of these are made of. Ours, which are changed, are in projects/
UPSTREAM=(('android_translation_layer','https://gitlab.com/android_translation_layer/android_translation_layer.git','2db81583224fa23503ef38ada9dcc25340a5652a'),
    ('art_standalone','https://gitlab.com/android_translation_layer/art_standalone.git','a1edfc40e8cea3644d80e4e776d3fa7fc397a1c2'))

def asks(p):
    return p['o'] not in OURS|FREE and all(re.search(r'GPL|MPL',one) for one in p['L'].split(' OR '))

def save(path,data,digest=None):
    if digest and hashlib.sha512(data).hexdigest()!=digest: sys.exit(f'{path}: not the file that Alpine used')
    os.makedirs(os.path.dirname(path),exist_ok=True); open(path,'wb').write(data)

os.makedirs(out,exist_ok=True)
for p,url,commit in UPSTREAM:
    subprocess.run(['git','init','-q','--bare',f'{out}/{p}.git'],check=True); subprocess.run(['git','-C',f'{out}/{p}.git','fetch','-q','--depth','1',url,commit],check=True)
for name,folder,commit in ('lkl-linux','out/gx/linux','HEAD'),*((p,f'projects/{p}','base') for p in ('ffmpeg',)),*((p,f'{out}/{p}.git','FETCH_HEAD') for p,_,_ in UPSTREAM):
    subprocess.run(['bash','-o','pipefail','-c','git -C "$0" archive --prefix="$1/" "$3" | xz -T0 > "$2/$1.tar.xz"',folder,name,out,commit],check=True); print(name,flush=True)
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
