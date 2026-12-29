# licences.py TEXT INSTALLED IMAGE: TEXT with @TABLE@ replaced by Alpine's packages (apk's database INSTALLED) that have a file in the folder IMAGE
import os,subprocess,sys
ours={'art_standalone','bionic_translation','android-translation-layer','libopensles-standalone','vulkan-loader'}   # what this repository makes in place of these has their files' names

def real(path):
    # neither missing, nor one of the empty libraries that build/image/libraries.py makes, nor a link of image/usr/lib for Android's name of a library
    if os.path.islink(path): return not path.endswith('.so')
    return os.path.isfile(path) and b'empty library called:' not in open(path,'rb').read()

def shipped(installed,image):
    packages=[]; package={}; folder=''
    for line in open(installed).read().split('\n')+['']:
        if not line:
            if package: packages.append(package)
            package={}; folder=''; continue
        key,value=line[0],line[2:]
        if key=='F': folder=value
        elif key=='R': package.setdefault('files',[]).append(os.path.join(folder,value))
        else: package[key]=value
    return [p for p in sorted(packages,key=lambda p:p['P']) if p['o'] not in ours and any(real(os.path.join(image,f)) for f in p.get('files',[]))]

def fetch(url): return subprocess.run(['curl','-sSfL','--retry','2','-m','600',url],check=True,stdout=subprocess.PIPE).stdout

def recipe(p):
    """What Alpine built package P from: its APKBUILD, and (name, address, SHA-512) of each source; Alpine's own files have an address in aports"""
    for area in 'main','community','testing':
        base=f"https://raw.githubusercontent.com/alpinelinux/aports/{p['c']}/{area}/{p['o']}/"
        try: script=fetch(base+'APKBUILD'); break
        except subprocess.CalledProcessError: pass
    else: raise LookupError('no APKBUILD in aports')
    # an APKBUILD is a shell script: run without rights and without a network
    out=subprocess.run(['unshare','--net','su','-s','/bin/sh','nobody','-c','startdir=/; srcdir=/; pkgdir=/; eval "$(cat)" > /dev/null; echo $source; echo $sha512sums'],input=script,check=True,stdout=subprocess.PIPE).stdout.decode().split('\n')
    sums=out[1].split(); sums=dict(zip(sums[1::2],sums[::2])); sources=[]
    for s in out[0].split():
        name,_,url=s.rpartition('::'); name=name or os.path.basename(url); sources.append((name,url if '://' in url else base+url,sums[name]))
    return script,sources

if __name__=='__main__':
    text,installed,image=sys.argv[1:]
    rows=['| Package | Version | Licence | Commit |','| --- | --- | --- | --- |']
    rows+=[f"| {p['P']} | {p['V']} | {p['L']} | {p['c'][:12]} |" for p in shipped(installed,image)]
    print(open(text).read().replace('@TABLE@','\n'.join(rows)),end='')
