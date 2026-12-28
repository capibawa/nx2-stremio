# font.py IN.ttf WEIGHT OUT.ttf: one weight of Jost, with the letters of the start screen's texts (ASCII) and their kerning in the old table (kern), the only
# one that FreeType reads. In GPOS it is a single table of classes
import sys
from fontTools import subset
from fontTools.ttLib import TTFont, newTable
from fontTools.ttLib.tables._k_e_r_n import KernTable_format_0
from fontTools.varLib import instancer

f = instancer.instantiateVariableFont(TTFont(sys.argv[1], recalcTimestamp=False), {'wght': int(sys.argv[2])})
o = subset.Options(layout_features=['kern'], hinting=False, name_IDs=[0, 1, 2, 13, 14], notdef_outline=True); s = subset.Subsetter(o)
s.populate(unicodes=range(0x20, 0x7F)); s.subset(f)

[lookup] = f['GPOS'].table.LookupList.Lookup; [t] = lookup.SubTable; pairs = {}
for a in t.Coverage.glyphs:
    for b in f.getGlyphOrder():
        v = t.Class1Record[t.ClassDef1.classDefs.get(a, 0)].Class2Record[t.ClassDef2.classDefs.get(b, 0)].Value1
        if v and getattr(v, 'XAdvance', 0): pairs[a, b] = v.XAdvance
k = KernTable_format_0(); k.version = 0; k.coverage = 1; k.apple = False; k.kernTable = pairs
del f['GPOS']; f['kern'] = newTable('kern'); f['kern'].version = 0; f['kern'].kernTables = [k]
f.save(sys.argv[3]); print(sys.argv[3], len(pairs), 'pairs')
