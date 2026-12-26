"""tzdata.py ZONEINFO_DIR VERSION OUT: (version as 2026a) the one file Android's Java reads time zones from, made of a system's zone files (libcore's ZoneInfoDB)."""
import os, struct, sys
top, version, out = sys.argv[1:]
zones = {}
for d, dirs, files in os.walk(top):
    if d == top: dirs[:] = [x for x in dirs if x not in ('posix', 'right')]
    for f in files:
        b = open(os.path.join(d, f), 'rb').read()
        if b[:4] == b'TZif': zones[os.path.relpath(os.path.join(d, f), top).encode()] = b
index, data, at = b'', b'', {}
for name in sorted(zones):
    b = zones[name]
    utc, std, leap, times, types, chars = struct.unpack('>6i', b[20:44])
    one = b[:44 + times * 5 + types * 6 + chars + leap * 8 + std + utc]  # Java reads the first, 32 bit part only
    if not times and struct.unpack('>i', b[len(one) + 32:len(one) + 36])[0]: sys.exit(f'{name}: no 32 bit part (zic -b fat)')
    if one not in at: at[one] = len(data); data += one + bytes(-len(one) % 4)
    if len(name) > 40: sys.exit(f'{name}: too long')
    index += struct.pack('>40siii', name, at[one], len(one), 0)
tab = open(os.path.join(top, 'zone.tab'), 'rb').read()
if len(version) != 5: sys.exit('version?')
head = struct.pack('>12siii', b'tzdata' + version.encode(), 24, 24 + len(index), 24 + len(index) + len(data))
with open(out, 'wb') as f: f.write(head + index + data + tab)
print(f'tzdata: {len(zones)} zones of {version}')
