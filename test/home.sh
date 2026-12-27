# home.sh: the home page has to look the same just after a sign-in and signed in from the start. All other walks sign in, and that page brings along what the home page
# then finds there: fonts that came later made its texts wider than their places
export ROWS=1; bash test/walk.sh home && HOME_DISK=out/test/home/home.ext4 bash test/walk.sh homein && python3 - <<'END'
import glob,sys
import numpy as np
from PIL import Image
a,b=(np.asarray(Image.open(sorted(glob.glob(f'out/test/{w}/frames/*.ppm'))[-1]).convert('RGB')).astype(int) for w in('home','homein'))
n=(abs(a-b).max(-1)>24).sum(); print(('ok' if n<50 else 'not the same')+f': home and homein, {n} dots differ'); sys.exit(int(n>=50))
END
