# the last N pictures of a run, small and numbered: sheet.py out/test/NAME N [STEP] [COLUMNS], into its sheet.png
import sys,glob
from PIL import Image,ImageDraw
run,last=sys.argv[1],int(sys.argv[2]); step=int(sys.argv[3]) if len(sys.argv)>3 else 1; cols=int(sys.argv[4]) if len(sys.argv)>4 else 8
L=sorted(glob.glob(run+'/frames/*.ppm'))[-last:][::step]
if not L: sys.exit()
w=1600//cols; h=w*9//16; S=Image.new('RGB',(w*cols,h*-(-len(L)//cols)))
for i,f in enumerate(L):
    try: im=Image.open(f).convert('RGB')
    except OSError: continue
    im=im.resize((w,h)); ImageDraw.Draw(im).text((4,h-14),f[-8:-4],fill='white',stroke_width=2,stroke_fill='black'); S.paste(im,(i%cols*w,i//cols*h))
S.save(run+'/sheet.png')
