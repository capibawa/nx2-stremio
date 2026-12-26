# test.py: the console program's update (gx/update.c) against a stand-in for GitHub, on a pretend card
import hashlib,http.server,os,re,shutil,subprocess,sys,tempfile,threading,time
HERE=os.path.dirname(os.path.abspath(__file__)); T=tempfile.mkdtemp(); PORT=8765; IMAGE,PROGRAM='nx2-stremio.img','nx2-stremio.nro'
def build(v):
    out=f'{T}/test-{v}'
    subprocess.run(['cc','-O1','-g','-Wall','-Wno-unused-function','-fsanitize=address,undefined',f'-DGX_VERSION="{v}"','-DUPDATE_DIR="."','-DUPDATE_WAIT=0',
        f'-DUPDATE_RELEASES="http://127.0.0.1:{PORT}/"','-I',HERE,'-I',HERE+'/../../gxsrc/gx',HERE+'/test.c','-o',out,'-lcurl','-lcrypto','-lpthread'],check=True)
def contents(v,name): return (f'{name} {v} '*40000).encode()
def manifest(v): return ''.join([f'version={v}\ntag=v{v}\n']+[f'file={n} {len(contents(v,n))} {hashlib.sha256(contents(v,n)).hexdigest()}\n' for n in (PROGRAM,IMAGE)]).encode()
newest,fault,asked='1.0.0','',[]
class Server(http.server.BaseHTTPRequestHandler):
    def log_message(self,*a): pass
    def do_GET(self):
        asked.append(self.path)
        if self.path.startswith('/latest/'):
            if fault=='none': return self.send_error(404)
            self.send_response(302); self.send_header('Location',f'/download/v{newest}/'+self.path.split('/')[-1]); self.send_header('Content-Length','0'); return self.end_headers()
        v,name=re.match(r'/download/v([\d.]+)/(.+)',self.path).groups()
        data=manifest(v) if name=='manifest.txt' else contents(v,name)
        if fault=='page' and name=='manifest.txt': data=b'<html>Sign in to this network</html>'
        at=int((re.match(r'bytes=(\d+)',self.headers.get('Range') or '') or [0,0])[1])
        if fault=='damaged' and name==IMAGE: data=b'x'*len(data)
        self.send_response(206 if at else 200)
        if at: self.send_header('Content-Range',f'bytes {at}-{len(data)-1}/{len(data)}')
        self.send_header('Content-Length',str(len(data)-at)); self.end_headers()
        data=data[at:]
        if fault=='short' and name==PROGRAM: data=data[:300000]
        for i in range(0,len(data),65536):
            if fault=='slow': time.sleep(.1)
            try: self.wfile.write(data[i:i+65536])
            except OSError: return   # stopped by the other side
threading.Thread(target=http.server.ThreadingHTTPServer(('127.0.0.1',PORT),Server).serve_forever,daemon=True).start()
card=T+'/card'
def fresh():
    shutil.rmtree(card,ignore_errors=True); os.mkdir(card)
    for n in (IMAGE,PROGRAM): open(f'{card}/{n}','wb').write(contents('1.0.0',n))
    open(card+'/stremio-data.ext4','w').write('mine')
def on_card(name):
    p=f'{card}/{name}'
    return open(p,'rb').read().split(b' ',2)[1].decode() if os.path.exists(p) else None
def run(action,**env):   # by the program that is on the card
    v=on_card(PROGRAM); r=subprocess.run([f'{T}/test-{v}',action],cwd=card,env={**os.environ,**env},capture_output=True,text=True)
    if r.returncode not in (0,9) or 'Sanitizer' in r.stderr: print(r.stdout,r.stderr); sys.exit(1)
    return r.stdout.strip()
bad=0
def check(what,is_,wanted):
    global bad
    if is_!=wanted: bad+=1
    print('ok  ' if is_==wanted else 'BAD ',what,'' if is_==wanted else f': {is_!r}, not {wanted!r}')
def both(): return on_card(IMAGE),on_card(PROGRAM)
for v in ('1.0.0','1.0.1','1.0.2'): build(v)

fresh(); run('watch'); check('no newer release: nothing to say',run('begin'),'nothing')
fault='none'; run('watch'); check('no release at all: nothing to say',run('begin'),'nothing')
fault='page'; newest='1.0.1'; run('watch'); check('a page in place of the manifest: nothing to say',run('begin'),'nothing')
fault=''; run('watch'); check('a newer one is offered at the next start',run('begin'),'offered 1.0.1')
run('later'); check('not now: not at the next start',run('begin'),'nothing')
run('watch'); check('not now: nor after it is found again',run('begin'),'nothing')
s=open(card+'/update.txt').read(); open(card+'/update.txt','w').write(re.sub(r'later=\d+','later=1',s)); check('but a week later',run('begin'),'offered 1.0.1')
run('later'); newest='1.0.2'; run('watch'); check('and a newer one at once',run('begin'),'offered 1.0.2')

fresh(); newest='1.0.1'; run('watch'); fault='short'; check('a download that stops says so',run('install'),'The download stopped'); check('and changes nothing',both(),('1.0.0','1.0.0'))
fault=''; asked.clear(); check('the next try works',run('install'),'installed'); check('without the image again',[p for p in asked if p.endswith(IMAGE)],[])
check('both files are new',both(),('1.0.1','1.0.1')); check('the old ones are kept',(on_card(IMAGE+'.old'),on_card(PROGRAM+'.old')),('1.0.0','1.0.0'))
check('nothing else is left',sorted(os.listdir(card)),sorted([IMAGE,PROGRAM,IMAGE+'.old',PROGRAM+'.old','stremio-data.ext4','update.txt'])); check('the data is untouched',open(card+'/stremio-data.ext4').read(),'mine')
check('first start of the new one',run('begin'),'nothing'); check('it ended before it was on the screen',run('begin'),'did not start')
check('going back',run('back'),'1'); check('both files are the old ones',both(),('1.0.0','1.0.0')); check('nothing is left of the new one',[f for f in os.listdir(card) if 'old' in f or 'failed' in f],[])
run('watch'); check('it is not offered again',run('begin'),'nothing'); newest='1.0.2'; run('watch'); check('but the next one is',run('begin'),'offered 1.0.2')

fresh(); newest='1.0.1'; run('install'); run('begin'); run('watch'); check('a new version that works is not doubted',run('begin'),'nothing')
newest='1.0.2'; run('watch'); check('an update after an update',run('install'),'installed'); check('keeps the one before',on_card(PROGRAM+'.old'),'1.0.1')

fresh(); newest='1.0.1'; fault='damaged'; check('a damaged file',run('install'),'The download was damaged on its way'); check('changes nothing',both(),('1.0.0','1.0.0'))
fault='none'; check('no server',run('install'),"No connection to the update's server")
fault=''; newest='1.0.0'; check('a withdrawn release',run('install'),'The update was withdrawn')
newest='1.0.1'; fault='slow'; check('stopped by the user',run('stop'),'The download stopped'); fault=''; check('changes nothing',both(),('1.0.0','1.0.0'))

def cuts(name,prepare,action,ends):   # the power fails before each change of the card in turn
    seen=set()
    for cut in range(1,40):
        prepare(); run(action,CUT=str(cut)); before=both()
        if before[1] is None: seen.add('no program'); continue   # between two renames: README
        run('begin'); seen.add(both())
        if before==ends and not [f for f in os.listdir(card) if f.endswith('.part') or f.endswith('.failed')]: break
    check(f'{name}, cut short at any point: old or new, never half',seen,{('1.0.0','1.0.0'),('1.0.1','1.0.1'),'no program'})
cuts('installing',fresh,'install',('1.0.1','1.0.1'))
def installed(): fresh(); run('install'); run('begin')
cuts('going back',installed,'back',('1.0.0','1.0.0'))
shutil.rmtree(T); print('failed:',bad); sys.exit(bad!=0)
