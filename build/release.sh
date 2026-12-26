# release.sh: a release, from the image and the console program as they are. Five files, to be offered side by side: the zip with the files for the
# SD card, the readme and the licences; the source of everything in it, ours (source/, the repository) and the others' (upstream/); and what the
# console program updates itself from (gx/update.c): manifest.txt and the two files that it names
set -eE -o pipefail
cd /tmp/w; V=$(sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' gxsrc/gx/version.h); P=/tmp/w/rel; O=${OUT:-/tmp/w/release-$V}; N=nx2-stremio-$V; D=$P/zip; R=$P/$N-source/source
strings -n 4 nro1080.nro | grep -Fx "$V" > /dev/null || { echo "nro1080.nro is not version $V (console.sh)"; exit 1; }
[ "$(unsquashfs -cat gxw/app.sqfs usr/share/stremio/version)" = "$V" ] || { echo "app.sqfs is not version $V (image.sh)"; exit 1; }
read -r url _ < image/app; grep -qF "($url)" README.md || { echo "README.md has another address of Stremio's app than image/app"; exit 1; }
rm -rf $P; mkdir -p $D/switch/nx2-stremio $R $O
cp nro1080.nro $D/switch/nx2-stremio/nx2-stremio.nro; cp gxw/app.sqfs $D/switch/nx2-stremio/nx2-stremio.img

# the list of licences has Alpine's packages of which something is left in the image
python3 -I build/release/licences.py build/release/licences.md a64/atldev/lib/apk/db/installed a64/astage > $P/licences.md; mv $P/licences.md licences/README.md
bash build/source.sh $R; cp -r $R/licences $D/; sed '/^<img /,/^Films shown/d' $R/README.md | cat -s > $D/README.md   # without the pictures, which are not in the zip

# sources.py takes a while: again only with another list of packages, or another commit or version of what we changed
cat $R/licences/README.md $R/setup.sh $R/build/{all,wolfssl}.sh > $P/list
cmp -s $P/list srcs/list || { rm -rf srcs; python3 build/release/sources.py a64/atldev/lib/apk/db/installed a64/astage srcs; cp $P/list srcs/list; }
cp -al srcs $P/$N-source/upstream; rm $P/$N-source/upstream/list

rm -f $O/$N.zip $O/$N-source.tar; (cd $D; zip -qr $O/$N.zip README.md licences switch); tar -C $P --owner=0 --group=0 -cf $O/$N-source.tar $N-source
cp $D/switch/nx2-stremio/nx2-stremio.{nro,img} $O/
( cd $O; printf 'version=%s\ntag=v%s\n' $V $V; for f in nx2-stremio.nro nx2-stremio.img; do echo "file=$f $(stat -c %s $f) $(sha256sum < $f | cut -c1-64)"; done ) > $P/manifest.txt; cp $P/manifest.txt $O/
rm -rf $O/README.md $O/source; cp $D/README.md $O/; cp -r $R $O/source; ls -la $O; find $R -type f | wc -l
