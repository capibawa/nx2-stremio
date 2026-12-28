# symbols.py FONT FOLDER: leaves only the characters in FONT that no other font in FOLDER has, so that it never replaces an emoji or a letter
import os,sys
from glob import glob
from fontTools.subset import Subsetter
from fontTools.ttLib import TTFont
font=TTFont(sys.argv[1],recalcTimestamp=False); chars=set(font.getBestCmap())
for p in glob(sys.argv[2]+'/*.ttf'):
    if not os.path.samefile(p,sys.argv[1]): chars-=set(TTFont(p,lazy=True).getBestCmap())
s=Subsetter(); s.populate(unicodes=chars); s.subset(font)
# Roboto's line height, which the emoji have too: its own is a third more, and a line with a symbol would push the last one out of its box
roboto=TTFont(sys.argv[2]+'/Roboto-Regular.ttf'); em=font['head'].unitsPerEm/roboto['head'].unitsPerEm
up,down=(round(v*em) for v in (roboto['hhea'].ascent,roboto['hhea'].descent)); h,o=font['hhea'],font['OS/2']
h.ascent=o.sTypoAscender=o.usWinAscent=up; h.descent=o.sTypoDescender=down; o.usWinDescent=-down; h.lineGap=o.sTypoLineGap=0
font.save(sys.argv[1])
