# Noto Color Emoji with its pictures at half the size and 128 colours, for a 1280x720 screen: emoji.py IN OUT
import io,sys
from fontTools.ttLib import TTFont
from PIL import Image
f=TTFont(sys.argv[1],recalcTimestamp=False); half=lambda v:round(v/2)
for data,loc in zip(f['CBDT'].strikeData,f['CBLC'].strikes):
    b=loc.bitmapSizeTable; b.ppemX=half(b.ppemX); b.ppemY=half(b.ppemY)
    for m in (b.hori,b.vert):
        for k in ('ascender','descender','widthMax','minOriginSB','minAdvanceSB','maxBeforeBL','minAfterBL'): setattr(m,k,half(getattr(m,k)))
    for g in data.values():
        im=Image.open(io.BytesIO(g.imageData)).convert('RGBA'); im=im.resize((half(im.width),half(im.height)),Image.LANCZOS).quantize(32,Image.Quantize.FASTOCTREE)
        o=io.BytesIO(); im.save(o,'PNG',optimize=True); g.imageData=o.getvalue(); m=g.metrics
        m.width,m.height=im.size; m.BearingX=half(m.BearingX); m.BearingY=half(m.BearingY); m.Advance=half(m.Advance)
f.save(sys.argv[2])
