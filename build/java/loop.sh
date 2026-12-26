# compile the stand-ins, dropping each one the compiler refuses, until it compiles
cd /tmp/w; cp build/java/refused.txt dropped.txt
for i in 1 2 3; do
 rm -rf stubsrc; cp -a atlsrc/src/api-impl stubsrc; python3 -I build/java/classes.py sdk/android-24.jar miss.txt stubsrc dropped.txt && python3 -I build/java/stubs.py miss.txt stubsrc dropped.txt || exit 1
 docker run --rm -v /tmp/w/stubsrc:/s:ro -v /tmp/w:/o -v /tmp/w/build/java/compile.sh:/j.sh:ro atl-build sh /j.sh > jc.log 2>&1; tail -1 jc.log
 python3 -I - <<'P'
import re
bad=set();other=[]
for l in open('/tmp/w/javac.txt',errors='replace'):
    m=re.match(r'\./(\S+\.java):(\d+): error: (.*)',l)
    if not m: continue
    s=open('/tmp/w/stubsrc/'+m[1]).read().split('\n')[int(m[2])-1]
    k=re.search(r'// (android/\S+)$',s)
    if k: bad.add(k[1])
    else: other.append(l.strip()[:200])
open('/tmp/w/dropped.txt','a').write('\n'.join(sorted(bad))+'\n'); print('dropped',len(bad),'other',len(other)); print('\n'.join(other[:25]))
open('/tmp/w/stop','w').write('' if bad else 'x')
P
 [ -s stop ] && break; done
