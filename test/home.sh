# home.sh: the home page has to look the same just after a sign-in and signed in from the start. All other walks sign in, and that page brings along what the home page
# then finds there: fonts that came later made its texts wider than their places. In Arabic it has to be mirrored: the side menu is then at the right
export ROWS=1; IN=out/test/home/arabic.ext4 XML=/d/stremio-tv.apk_/shared_prefs/core.xml
arabic() {
	cp --sparse=always out/test/home/home.ext4 $IN; e2fsck -fy $IN > /dev/null   # returns 1 when it wrote what the killed walk had left in the journal
	debugfs -R "cat $XML" $IN 2> /dev/null | sed 's/interfaceLanguage&quot;:&quot;eng/interfaceLanguage\&quot;:\&quot;ar-AR/' > /tmp/core.xml
	grep -q ar-AR /tmp/core.xml || { echo "not found: Stremio's language in $XML"; return 1; }
	printf 'rm %s\nwrite /tmp/core.xml %s\n' $XML $XML | debugfs -w $IN > /dev/null 2>&1
}
bash test/walk.sh home && HOME_DISK=out/test/home/home.ext4 bash test/walk.sh homein && arabic && HOME_DISK=$IN bash test/walk.sh homear && python3 - <<'END'
import glob,sys
import numpy as np
from PIL import Image
a,b,c=(np.asarray(Image.open(sorted(glob.glob(f'out/test/{w}/frames/*.ppm'))[-1]).convert('RGB')).astype(int) for w in('home','homein','homear'))
bad=0   # the icons themselves are not mirrored: 113 dots have them in the middle
for name,x,y in ('home and homein',a,b),('the side menus of homein and homear',b[:,:113],c[:,-113:]):
	n=(abs(x-y).max(-1)>24).sum(); bad|=n>=50; print(('ok' if n<50 else 'not the same')+f': {name}, {n} dots differ')
sys.exit(int(bad))
END
