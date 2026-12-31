# test.py: the console program's update (gx/update.c) against a stand-in for GitHub, on a pretend card
import http.server,os,random,re,resource,shutil,signal,subprocess,sys,tempfile,threading,time
HERE=os.path.dirname(os.path.abspath(__file__)); T=tempfile.mkdtemp(); PORT=8765; IMAGE,PROGRAM='nx2-stremio.img','nx2-stremio.nro'
def build(v):
    out=f'{T}/test-{v}'
    subprocess.run(['cc','-O1','-g','-Wall','-Wno-unused-function','-fsanitize=address,undefined',f'-DGX_VERSION="{v}"','-DUPDATE_DIR="."','-DUPDATE_WAIT=0',
        f'-DUPDATE_RELEASES="http://127.0.0.1:{PORT}/releases/"','-I',HERE,'-I',HERE+'/../../projects/chromium-nx/gx',HERE+'/test.c','-o',out,'-lcurl','-lz','-lpthread'],check=True)
def contents(v,name):   # zip leaves the image as it is, and packs the program
    r=random.Random(name+v); return f'{name} {v} '.encode()+(r.randbytes(2500000) if name==IMAGE else r.randbytes(800000).hex().encode())
def pack(v,names=(PROGRAM,IMAGE)):   # as build/release.sh does
    d=f'{T}/zip-{v}'; shutil.rmtree(d,ignore_errors=True); os.makedirs(d+'/switch/nx2-stremio')
    open(d+'/README.md','w').write('Stremio\n')
    for n in names: open(f'{d}/switch/nx2-stremio/{n}','wb').write(contents(v,n))
    subprocess.run(['zip','-qr','out.zip','README.md','switch'],cwd=d,check=True); return open(d+'/out.zip','rb').read()
newest,fault,asked='1.0.0','',[]
class Server(http.server.BaseHTTPRequestHandler):
    def log_message(self,*a): pass
    def send_to(self,where): self.send_response(302); self.send_header('Location',where); self.send_header('Content-Length','0'); self.end_headers()
    def do_HEAD(self):
        if fault=='none': self.send_response(404); return self.end_headers()
        if self.path!='/releases/latest' and not (fault=='renamed' and self.path=='/new/releases/latest'): self.send_response(200); return self.end_headers()
        self.send_to('/login' if fault=='page' else '/new/releases/latest' if fault=='renamed' and self.path=='/releases/latest' else f'/releases/tag/v{newest}')
    def do_GET(self):
        m=re.fullmatch(r'/releases/download/v([\d.]+)/(nx2-stremio-\1\.zip)',self.path)
        if m: return self.send_to(f'/files/{m[1]}')
        data=bytearray(zips[self.path.split('/')[-1]] if fault!='half' else pack('1.0.1',[IMAGE]))
        if fault=='damaged': data[len(data)//2]^=1
        at=int((re.match(r'bytes=(\d+)',self.headers.get('Range') or '') or [0,0])[1])
        asked.append(at)
        if at>=len(data): self.send_response(416); self.send_header('Content-Length','4'); self.end_headers(); return self.wfile.write(b'none')
        self.send_response(206 if at else 200)
        if at: self.send_header('Content-Range',f'bytes {at}-{len(data)-1}/{len(data)}')
        self.send_header('Content-Length',str(len(data)-at)); self.end_headers()
        data=data[at:]
        if fault=='short': data=data[:300000]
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
def run(action,room=None,**env):   # by the program that is on the card, which takes files of up to room bytes
    def full():
        if room: signal.signal(signal.SIGXFSZ,signal.SIG_IGN); resource.setrlimit(resource.RLIMIT_FSIZE,(room,room))
    v=on_card(PROGRAM); r=subprocess.run([f'{T}/test-{v}',action],cwd=card,env={**os.environ,**env},capture_output=True,text=True,preexec_fn=full)
    if r.returncode not in (0,9) or 'Sanitizer' in r.stderr: print(r.stdout,r.stderr); sys.exit(1)
    return r.stdout.strip()
bad=0
def check(what,is_,wanted):
    global bad
    if is_!=wanted: bad+=1
    print('ok  ' if is_==wanted else 'BAD ',what,'' if is_==wanted else f': {is_!r}, not {wanted!r}')
def both(): return on_card(IMAGE),on_card(PROGRAM)
for v in ('1.0.0','1.0.1','1.0.2'): build(v)
zips={v:pack(v) for v in ('1.0.1','1.0.2')}; ZIP=len(zips['1.0.1'])

fresh(); run('watch'); check('no newer release: nothing to say',run('begin'),'nothing')
fault='none'; run('watch'); check('no release at all: nothing to say',run('begin'),'nothing')
fault='page'; newest='1.0.1'; run('watch'); check('a page to sign in to the network: nothing to say',run('begin'),'nothing')
fault=''; run('watch'); check('a newer one is offered at the next start',run('begin'),'offered 1.0.1')
run('later'); check('not now: not at the next start',run('begin'),'nothing')
run('watch'); check('not now: nor after it is found again',run('begin'),'nothing')
s=open(card+'/update.txt').read(); open(card+'/update.txt','w').write(re.sub(r'later=\d+','later=1',s)); check('but a week later',run('begin'),'offered 1.0.1')
run('later'); newest='1.0.2'; run('watch'); check('and a newer one at once',run('begin'),'offered 1.0.2')

fresh(); newest='1.0.1'; run('watch'); fault='short'; check('a download that stops says so',run('install'),'The download stopped'); check('and changes nothing',both(),('1.0.0','1.0.0'))
fault=''; asked.clear(); check('the next try works',run('install'),'installed'); check('and goes on where it stopped',asked,[300000])
check('both files are new',both(),('1.0.1','1.0.1')); check('the old ones are kept',(on_card(IMAGE+'.old'),on_card(PROGRAM+'.old')),('1.0.0','1.0.0'))
check('nothing else is left',sorted(os.listdir(card)),sorted([IMAGE,PROGRAM,IMAGE+'.old',PROGRAM+'.old','stremio-data.ext4','update.txt'])); check('the data is untouched',open(card+'/stremio-data.ext4').read(),'mine')
check('first start of the new one',run('screen'),'nothing'); check('it ended before Stremio was on the screen',run('screen'),'did not start')
check('going back',run('back'),'1'); check('both files are the old ones',both(),('1.0.0','1.0.0')); check('nothing is left of the new one',[f for f in os.listdir(card) if 'old' in f or 'failed' in f],[])
run('watch'); check('it is not offered again',run('begin'),'nothing'); newest='1.0.2'; run('watch'); check('but the next one is',run('begin'),'offered 1.0.2')

fresh(); newest='1.0.1'; run('install'); check('the new one ends while it opens the screen',(run('begin'),run('begin')),('nothing','had no screen'))
check('the old one comes back without a question',run('none'),'1'); check('both files are the old ones',both(),('1.0.0','1.0.0')); run('watch'); check('it is not offered again',run('begin'),'nothing')
check('without a new one there is nothing to go back to',(run('none'),both()),('0',('1.0.0','1.0.0')))
fresh(); run('install'); run('screen'); run('watch'); check('nor from one that works',(run('none'),both()),('0',('1.0.1','1.0.1')))
fresh(); newest='1.0.1'; fault='renamed'; run('watch'); check('a repository with a new name',run('begin'),'offered 1.0.1'); fault=''
fresh(); newest='1.0.1'; run('install'); run('begin'); run('watch'); check('a new version that works is not doubted',run('begin'),'nothing')
newest='1.0.2'; run('watch'); check('an update after an update',run('install'),'installed'); check('keeps the one before',on_card(PROGRAM+'.old'),'1.0.1')

fresh(); newest='1.0.1'
for fault,what in ('damaged','a damaged download'),('half','a zip without the program'):
    check(what,run('install'),'The download was damaged on its way'); check('changes nothing',both(),('1.0.0','1.0.0')); check('and is not kept',sorted(os.listdir(card)),sorted([IMAGE,PROGRAM,'stremio-data.ext4']))
fault=''; check('a card that is full while it downloads',run('install',room=1000000),'The SD card is full'); check('changes nothing',both(),('1.0.0','1.0.0'))
open(f'{card}/nx2-stremio-1.0.1.zip.part','wb').write(zips['1.0.1'])
check('or while it unpacks',run('install',room=2000000),'The SD card is full'); check('changes nothing',both(),('1.0.0','1.0.0'))
asked.clear(); check('with room again',run('install'),'installed'); check('nothing is downloaded twice',asked,[ZIP])
fresh()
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
