# icon.py OUT.jpg: the console program's icon, 256x256: our own drawing, a TV with a film's play sign, in the start screen's colours (overlay.c).
# Not Stremio's logo: its terms allow nobody else to use that. The console rounds the corners itself.
import sys
from PIL import Image,ImageDraw
K=4; N=256*K; im=Image.new('RGB',(N,N)); d=ImageDraw.Draw(im)
for y in range(N): t=y/N; d.line([(0,y),(N,y)],fill=tuple(round(a+(b-a)*t) for a,b in zip((0x2B,0x22,0x55),(0x12,0x10,0x20))))
def box(x0,y0,x1,y1,r,**k): d.rounded_rectangle([x0*K,y0*K,x1*K,y1*K],r*K,**k)
box(40,62,216,176,16,fill=(0x12,0x10,0x20),outline=(0x8A,0x70,0xF0),width=9*K)   # the screen
box(92,192,164,201,4,fill=(0x8A,0x70,0xF0))                                        # its foot
c,h=(131,119),26; p=[(c[0]-h*.72,c[1]-h),(c[0]-h*.72,c[1]+h),(c[0]+h,c[1])]; w=8
q=[(x*K,y*K) for x,y in p]; d.polygon(q,fill=(0xE8,0xEA,0xF0)); d.line(q+q[:2],fill=(0xE8,0xEA,0xF0),width=w*K,joint='curve')   # round corners
for x,y in q: d.ellipse([x-w*K/2,y-w*K/2,x+w*K/2,y+w*K/2],fill=(0xE8,0xEA,0xF0))
im.resize((256,256),Image.LANCZOS).save(sys.argv[1],quality=92)
