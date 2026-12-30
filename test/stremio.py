# Sandbox only: a proxy that answers Stremio's login and account calls with a made-up user, and passes the
# rest on: to the proxy at upstream-port of this machine, or by itself with 0. usage: stremio.py port upstream-port login-after-seconds [1|addon: send an announcement]
import asyncio,base64,mmap,os,re,ssl,json,struct,sys,time,zlib
UP=int(sys.argv[2]); D='out/test/server/'; T0=time.time()
ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(D+'s.pem',D+'s.key')
video=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); video.load_cert_chain(D+'chain.pem',D+'chain.key')   # chain.py
TLS=int(sys.argv[1])+1000   # VLC, MPV and the torrent server know no proxy: DIRECT=1, or PLAIN=1 for plain http
BASE=f'https://10.0.2.2:{TLS}' if os.environ.get('DIRECT') else f'http://10.0.2.2:{sys.argv[1]}' if os.environ.get('PLAIN') else 'https://video.test'
now='2026-12-24T00:00:00Z'
user=dict(_id='5f0000000000000000000001',email='test@example.invalid',fbId=None,fullname=None,avatar=None,anonymous=False,dateRegistered=now,lastModified=now,trakt=None,premium_expire=None,gdpr_consent={'tos':True,'privacy':True,'marketing':False,'from':'test'},gdpr={'tos':True,'privacy':True,'marketing':False,'from':'test'})
if os.environ.get('PROFILES'):   # a family with a paid account: the page of profiles
    person=lambda name,pin: dict(name=name,hasPin=pin,canManageAddons=False,avatar=None)
    user.update(premium_expire='2036-01-01T00:00:00Z',premiumPrefs=dict(catalogWeights=None,streamPresets=None,userProfiles={'5f0000000000000000000002':person('Ann',False),'5f0000000000000000000003':person('Bob',True)}))
cm=json.load(open(D+'cinemeta.json'))
addons=[dict(transportUrl='https://v3-cinemeta.strem.io/manifest.json',transportName='',manifest=cm,flags=dict(official=True,protected=True))]
# a made-up add-on, for the list of streams (their videos are in out/test/films)
addons.append(dict(transportUrl='https://api.strem.io/testaddon/manifest.json',transportName='',flags=dict(official=False,protected=False),manifest=dict(id='test.streams',version='1.0.0',behaviorHints=dict(configurable=True),name='Test streams',description='Made-up streams',resources=['stream','subtitles'],types=['movie','series'],idPrefixes=['tt'],catalogs=[])))
if os.environ.get('ROWS'):   # its two rows come first, with films that are new in cinemas
    addons[1]['manifest'].update(resources=['catalog','stream','subtitles'],types=['Movies','Series'],catalogs=[dict(type=t,id='new',name='TMDB Popular') for t in('Movies','Series')]); addons.reverse()
if os.environ.get('SERIES'):   # its first row has this one series, tt...
    addons[1]['manifest'].update(resources=['catalog','stream','subtitles'],catalogs=[dict(type='series',id='one',name='One')]); addons.reverse()
streams=[dict(name=f'Test\n{q}',title=f'Made.Up.Film.2026.{q}.WEB-DL.x264-TEST\n\U0001f464 {n} \U0001f4be {g} GB \u2699\ufe0f Test\n\U0001f1ec\U0001f1e7 / \U0001f1eb\U0001f1f7',url=BASE+'/testaddon/video/'+v) for q,n,g,v in (('2160p',12,18.4,'h264.mkv'),('1080p',245,4.21,'h264.mp4'),('720p',88,1.9,'hevc.mkv'),('480p',3,0.7,'none.mp4'),('360p',1,0.2,'short.mkv'),('HLS',9,1.0,'hls.m3u8'))]
if os.environ.get('FIRST'): streams[0]['url']=BASE+'/testaddon/video/'+os.environ['FIRST']   # another file for the first stream
# a torrent whose only seeder is torrent.py (h264.mp4, tracker on port 18090)
if os.path.exists('out/test/films/torrent.txt'): streams.append(dict(name='Test\ntorrent',title='h264.mp4 by torrent',infoHash=open('out/test/films/torrent.txt').read().strip(),fileIdx=0,sources=['tracker:http://10.0.2.2:18090/announce']))
if os.environ.get('WEB'): streams[:0]=[dict(name='Test\nweb',title=u,externalUrl=u) for u in ('https://www.example.com/film?id=1','intent://www.example.com/film?id=2#Intent;scheme=https;package=com.example.tv;end')]   # streams that are only a link
library=[dict(_id=i,name=n,type='movie',poster=f'https://images.metahub.space/poster/medium/{i}/img',posterShape='poster',removed=False,temp=False,_ctime=now,_mtime=f'2026-12-{23-k:02}T00:00:00Z',behaviorHints={},
    state=dict(lastWatched=f'2026-12-{23-k:02}T00:00:00Z',timeWatched=600000,timeOffset=600000,overallTimeWatched=600000,timesWatched=0,flaggedWatched=0,duration=6000000,video_id=i,watched=None,noNotif=False))
    for k,(i,n) in enumerate((('tt0111161','Shawshank'),('tt0068646','Godfather'),('tt0468569','Dark Knight'),('tt0050083','12 Angry Men'),('tt0108052','Schindler'),('tt0167260','Rings'),('tt0110912','Pulp Fiction'),('tt0137523','Fight Club')))] if os.environ.get('LIBRARY') else []   # films begun, for "Continue watching"
def answer(host,path,body):
    m=path.split('?')[0].split('/')[-1]
    if '/testaddon/stream/' in path: return dict(streams=streams)
    if '/testaddon/catalog/' in path and os.environ.get('ROWS'): return dict(metas=[dict(id=i,type='movie',name=i,poster=f'https://images.metahub.space/poster/medium/{i}/img',released=time.strftime('%Y-%m-%dT00:00:00.000Z',time.gmtime(time.time()-10*86400))) for i in('tt0111161','tt0068646','tt0468569','tt0050083','tt0108052','tt0167260')])
    if '/testaddon/catalog/' in path: i=os.environ['SERIES']; return dict(metas=[dict(id=i,type='series',name=os.environ.get('TITLE','Test series'),poster=f'https://images.metahub.space/poster/medium/{i}/img',background=f'https://images.metahub.space/background/medium/{i}/img')])
    if '/testaddon/subtitles/' in path: return dict(subtitles=[dict(id=f'test{i}',lang=('eng','fre')[i%2],url=f'{BASE}/testaddon/video/{i}/'+os.environ.get('SRT','addon.srt')) for i in range(int(os.environ.get('SUBS',2)))])   # a popular film has about 300
    if host.startswith('link'):
        if m=='create': return dict(result=dict(success=True,code='TEST',link='https://link.stremio.com/TEST',qrcode='data:image/png;base64,'+base64.b64encode(qr()).decode()))
        return dict(result=dict(success=True,authKey='test-auth-key')) if time.time()-T0>float(sys.argv[3]) else dict(error=dict(message='Waiting for the user',code=101))
    if m in('loginWithToken','login'): return dict(result=dict(authKey='test-auth-key',user=user))
    if m=='getUser': return dict(result=user)
    if m=='authenticateProfile': return dict(result=dict(authKey='test-auth-key-2',user=dict(user,_id=json.loads(body).get('profileId'),parent_id=user['_id'],premiumPrefs=None))) if json.loads(body).get('pin') in(None,'','1234') else dict(error=dict(message='Wrong PIN',code=3))
    if m=='addonCollectionGet': return dict(result=dict(addons=addons,lastModified=now))
    if m=='config': return json.load(open(os.environ.get('CONFIG','test/answers/config-plain.json')))   # features and offers: a copy of https://api.strem.io/config
    if m=='datastoreMeta': return dict(result=[[x['_id'],int(time.mktime(time.strptime(x['_mtime'],'%Y-%m-%dT%H:%M:%SZ'))*1000)] for x in library])
    if m=='datastoreGet': return dict(result=library)
    if m in('events','addonCollectionSet','datastorePut','logout'): return dict(result=dict(success=True))
    if m=='getModal' and len(sys.argv)>4: return dict(result=dict(id='test-announcement',title='Test announcement',message='A made-up announcement, to try its buttons.',imageUrl='https://images.metahub.space/background/medium/tt0111161/img',addon=dict(name='OpenSubtitles v3',manifestUrl='https://opensubtitles-v3.strem.io/manifest.json') if sys.argv[4]=='addon' else None,externalUrl=None if sys.argv[4]=='addon' else 'https://www.stremio.com/'))
    return dict(result=[])
def qr():  # a chequered stand-in, 290x290
    row=lambda y: b'\0'+bytes(0 if (x//10*7+y//10*5+(x//10)*(y//10))%3 else 255 for x in range(290))
    c=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    return b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',290,290,8,0,0,0,0))+c(b'IDAT',zlib.compress(b''.join(map(row,range(290)))))+c(b'IEND',b'')
async def pipe(r,w):
    try:
        while (b:=await r.read(65536)): w.write(b); await w.drain()
    except Exception: pass
    finally:
        try: w.close()
        except Exception: pass
async def serve(r,w,host):
    while True:
        h=await r.readuntil(b'\r\n\r\n'); L=h.decode('latin1').split('\r\n'); path=L[0].split(' ')[1]
        n=next((int(x.split(':')[1]) for x in L if x.lower().startswith('content-length:')),0); body=await r.readexactly(n) if n else b''
        if path.startswith('/testaddon/video/'):
            agent=next((x.split(':',1)[1].strip() for x in L if x.lower().startswith('user-agent:')),''); f=os.path.basename(path)
            print(f'{time.time()-T0:6.1f} {path} for {agent}',flush=True)
            if f=='none.mp4' and re.search(os.environ.get('NONE_FOR','$^'),agent): f=os.environ.get('H264','h264.mp4')   # missing, but not for these players
            if not os.path.exists('out/test/films/'+f) or re.search(os.environ.get('MISSING_FOR','$^'),agent): w.write(b'HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n'); await w.drain(); continue
            with open('out/test/films/'+f,'rb') as film: data=mmap.mmap(film.fileno(),0,access=mmap.ACCESS_READ)   # not read: a connection holds on to it
            size=len(data)
            first,last=next(((int(m[1]),int(m[2] or size-1)) for x in L if (m:=re.match(r'(?i)range: *bytes=(\d+)-(\d*)',x))),(0,size-1))
            print(f'{time.time()-T0:6.1f} {path} {first}-{last}',flush=True)
            w.write(b'HTTP/1.1 206 Partial Content\r\nContent-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\nContent-Range: bytes %d-%d/%d\r\nContent-Length: %d\r\n\r\n'%(first,last,size,last+1-first))
            if L[0].startswith('HEAD'): await w.drain(); continue
            rate=int(os.environ.get('RATE',0)); n=16384 if rate else 65536   # KB/s for each download, so that the reader waits for data as it does on the internet
            for i in range(first,last+1,n):
                w.write(data[i:min(i+n,last+1)]); await w.drain()
                if rate: await asyncio.sleep(n/1024/rate)
            continue
        img=path.startswith('/qr?'); a=qr() if img else json.dumps(answer(host,path,body)).encode()
        print(f'{time.time()-T0:6.1f} {host}{path[:120]} {body[:160]!r} -> {a[:80]!r}',flush=True)
        w.write(b'HTTP/1.1 200 OK\r\nContent-Type: %s\r\nAccess-Control-Allow-Origin: *\r\nContent-Length: %d\r\n\r\n'%(b'image/png' if img else b'application/json',len(a))+a); await w.drain()
async def client(r,w):
    try:
        h=await r.readuntil(b'\r\n\r\n'); t=h.split(b' ')[1].decode(); host=t.split(':')[0]
        if h.startswith(b'CONNECT') and host in('api.strem.io','link.stremio.com'):
            w.write(b'HTTP/1.1 200 OK\r\n\r\n'); await w.drain(); await w.start_tls(ctx); await serve(r,w,host); return
        if h.startswith(b'CONNECT') and host in('video.test','10.0.2.2'):
            w.write(b'HTTP/1.1 200 OK\r\n\r\n'); await w.drain(); await w.start_tls(video); await serve(r,w,'video'); return
        if t.startswith('/testaddon/'): r._buffer[:0]=h; await serve(r,w,'video'); return
        if h.startswith(b'CONNECT'): print(f'{time.time()-T0:6.1f} pass {t}',flush=True)
        if UP: ur,uw=await asyncio.open_connection('127.0.0.1',UP); uw.write(h)
        else:
            if not h.startswith(b'CONNECT'): print('mock: only https is passed on',t,flush=True); w.close(); return
            ur,uw=await asyncio.open_connection(host,int(t.rsplit(':',1)[1])); w.write(b'HTTP/1.1 200 OK\r\n\r\n'); await w.drain()
        await asyncio.gather(pipe(r,uw),pipe(ur,w))
    except (asyncio.IncompleteReadError,ConnectionError): w.close()
    except Exception as e: print('mock error',repr(e),flush=True); w.close()
async def direct(r,w):
    try: await serve(r,w,'video')
    except (asyncio.IncompleteReadError,ConnectionError): w.close()
async def main():
    await asyncio.start_server(direct,'127.0.0.1',TLS,ssl=video)
    async with await asyncio.start_server(client,'127.0.0.1',int(sys.argv[1])) as s: await s.serve_forever()
asyncio.run(main())
