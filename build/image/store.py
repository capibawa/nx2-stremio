# The same archive with its entries stored instead of compressed, for the compressed image (which does it
# better, and all at once) and so that the runtime can use the program code in place: store.py IN OUT [PREFIX to leave out...]
import sys,zipfile
src=zipfile.ZipFile(sys.argv[1]); out=zipfile.ZipFile(sys.argv[2],'w',zipfile.ZIP_STORED); n=0
for i in src.infolist():
    if i.is_dir() or i.filename.startswith(tuple(sys.argv[3:]) or '\0'): continue
    e=zipfile.ZipInfo(i.filename,(1980,1,1,0,0,0)); at=out.fp.tell()+30+len(e.filename.encode())
    pad=-at%4
    if pad: pad+=4; e.extra=b'\xff\xff'+(pad-4).to_bytes(2,'little')+bytes(pad-4)   # the data on a multiple of 4, as zipalign does
    d=src.read(i); out.writestr(e,d); n+=1
out.close()
z=zipfile.ZipFile(sys.argv[2]); a={i.filename:(i.CRC,i.file_size) for i in src.infolist()}
assert all(a[i.filename]==(i.CRC,i.file_size) for i in z.infolist()) and len(z.infolist())==n
