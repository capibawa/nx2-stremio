# What nothing here can show of Android's own resources, for store.py: its assets, XML files and sounds, which no code names,
# what watches and cars have, and pictures of another density than the screen's where one of its own is there.
#   unzip -Z1 framework-res.apk | resskip.py
import sys,re
DENSITY={'ldpi':120,'mdpi':160,'hdpi':240,'xhdpi':320,'xxhdpi':480,'xxxhdpi':640}
names=sys.stdin.read().split(); there={}
def picture(name):   # res/drawable-ldpi-v4/a.png: what the densities of one picture have in common, and 120
    m=re.match(r'(res/[^/]*?)-(x*[lmh]dpi)(-.*)',name); return m and (m[1]+m[3],DENSITY[m[2]])
for n in names:
    if p:=picture(n): there.setdefault(p[0],set()).add(p[1])
def taken(densities):   # by the resource table: the next higher one, or else the highest; 213 and 320 are DisplayMetrics.java's, 160 is its default
    return {min((d for d in densities if d>=screen),default=max(densities)) for screen in (160,213,320)}
for n in names:
    p=picture(n)
    if re.match(r'assets/|res/(xml|raw)\b|res/[^/]*-(watch|car)\b',n) or p and p[1] not in taken(there[p[0]]): print(n)
