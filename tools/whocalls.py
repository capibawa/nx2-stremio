# whocalls.py NAME...: every method of the app, libraries included, whose code names one of these methods or fields
import sys,zipfile,re
from loguru import logger; logger.remove()
from androguard.core.dex import DEX
z=zipfile.ZipFile('out/downloads/stremio.apk'); want=sys.argv[1:]
for n in z.namelist():
    if not re.fullmatch(r'classes\d*\.dex',n): continue
    b=z.read(n)
    if not any(w.encode() in b for w in want): continue
    d=DEX(b)
    for c in d.get_classes():
        for m in c.get_methods():
            if not m.get_code(): continue
            for i in m.get_instructions():
                o=i.get_output() if i.get_name()[:3] in('inv','ige','sge','ipu') else ''
                for w in want:
                    if '->'+w in o: print(w,'|',c.get_name(),m.get_name(),'|',o.split(',')[-1].strip()[:110])
