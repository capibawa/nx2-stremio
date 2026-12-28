# unhint.py FONT...: takes out the programs that fit letters to the pixels. With slight hinting, fontconfig's default, FreeType does that itself and never runs them
import sys
from fontTools.ttLib import TTFont
for p in sys.argv[1:]:
    f=TTFont(p,recalcTimestamp=False)
    if 'fpgm' not in f: continue
    for n in f['glyf'].keys(): f['glyf'][n].removeHinting()
    for t in 'fpgm','prep','cvt ','hdmx','VDMX','LTSH':
        if t in f: del f[t]
    f['maxp'].maxSizeOfInstructions=0; f.save(p)
