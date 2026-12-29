"""compare.py FOLDER: the scenes that test.c drew there against answers.npz, with numbers for each of 32 x 18 parts of a picture: its three colours, and how
much its dots differ (one that is not as sharp differs less). The answers are from the console program's code for OpenGL, which Vulkan's replaced
compare.py FOLDER new: makes the answers of what is there"""
import glob, os, sys
import numpy as np

SIZES = {'window-4k': (3840, 2160), 'hlg-hdr': (3840, 2160), 'bt601-full': (1280, 720), 'large-film': (1280, 720)}
folder, answers = sys.argv[1], os.path.join(os.path.dirname(__file__), 'answers.npz')

def look(path):
    name = os.path.basename(path)[:-5]
    w, h = SIZES.get(name, (1920, 1080))
    p = np.fromfile(path, 'u1').reshape(h, w, 4)
    if name.endswith('-hdr'):   # numbers of 10 bits
        bits = p.astype('u4') @ np.array([1, 1 << 8, 1 << 16, 1 << 24], 'u4')
        assert (bits >> 30 == 3).all(), name + ': not opaque'
        p = np.stack([bits >> s & 1023 for s in (0, 10, 20)], 2) / 4
    p = p[..., :3].astype('f4').reshape(18, h // 18, 32, w // 32, 3)
    return name, np.concatenate([p.mean((1, 3)), p.std((1, 3))], 2)

found = dict(map(look, sorted(glob.glob(folder + '/*.rgba'))))
if sys.argv[2:] == ['new']:
    np.savez_compressed(answers, **{n: v.astype('f2') for n, v in found.items()})
    sys.exit()
wanted, bad = np.load(answers), 0
for name in wanted.files:
    off = abs(found[name] - wanted[name]).max() if name in found else np.inf
    bad += off > 1
    print(f'{"ok" if off <= 1 else "WRONG"}: {name}, off by {off:.2f} of 255')
sys.exit(1 if bad else 0)
