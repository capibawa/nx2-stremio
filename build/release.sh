# release.sh: a release, from the image and the console program as they are. Two files, to be offered side by side under the tag v<version>: the zip
# with the files for the SD card, the readme and the licences, which the console program updates itself from (gx/update.c); and the source of
# everything in it, ours (source/, the repository) and the others' (upstream/), under a name that nobody takes for the download
set -eE -o pipefail
cd "$(dirname "$0")/.."; TOP=$PWD; V=$(sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' gxsrc/gx/version.h); P=$TOP/rel; O=${OUT:-$TOP/release-$V}; N=nx2-stremio-$V; D=$P/zip; R=$P/$N-source/source
strings nro1080.nro | grep -Fx "GX_VERSION=$V" > /dev/null || { echo "nro1080.nro is not version $V: it was made with GX_VERSION. Delete it"; exit 1; }
[ -z "$(git status --porcelain)" ] || { git status --short; echo "A release is made of what is committed: commit these changes first"; exit 1; }
read -r url _ < image/app; grep -qF "($url)" README.md || { echo "README.md has another address of Stremio's app than image/app"; exit 1; }
rm -rf $P; mkdir -p $D/switch/nx2-stremio $R $O
cp nro1080.nro $D/switch/nx2-stremio/nx2-stremio.nro; cp gxw/app.sqfs $D/switch/nx2-stremio/nx2-stremio.img

# the list of licences has Alpine's packages of which something is left in the image
python3 -I build/release/licences.py build/release/licences.md a64/atldev/lib/apk/db/installed a64/astage > $P/licences.md
cmp -s $P/licences.md licences/README.md || { mv $P/licences.md licences/README.md; python3 build/release/texts.py a64/atldev/lib/apk/db/installed a64/astage licences/alpine
	echo "Alpine's packages are not those of the last release: look at licences/, commit it and make the release again"; exit 1; }
git archive HEAD | tar -x -C $R; cp -r $R/licences $D/; sed '/^<img /,/^Films shown/d' $R/README.md | cat -s > $D/README.md   # without the pictures, which are not in the zip

# sources.py takes a while: again only with another list of packages, or another commit or version of what we changed
cat $R/licences/README.md $R/build/{sources,downloads,wolfssl}.sh > $P/list
cmp -s $P/list srcs/list || { rm -rf srcs; python3 build/release/sources.py a64/atldev/lib/apk/db/installed a64/astage srcs; cp $P/list srcs/list; }
cp -al srcs $P/$N-source/upstream; rm $P/$N-source/upstream/list

rm -f $O/$N.zip $O/source-code-for-developers.tar; find $D -exec touch -d @$(git log -1 --format=%ct) {} +; (cd $D; find README.md licences switch | LC_ALL=C sort | TZ=UTC zip -qX -@ $O/$N.zip)   # the same zip for the same commit
tar -C $P --owner=0 --group=0 -cf $O/source-code-for-developers.tar $N-source
rm -rf $O/README.md $O/source; cp $D/README.md $O/; cp -r $R $O/source; ls -la $O; find $R -type f | wc -l
