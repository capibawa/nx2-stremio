# release.sh: out/release/: the two files of a release, from the image and the console program as they are, to be offered side by side under the tag v<version>:
# the zip with the files for the SD card, the readme and the licences, which the console program updates itself from (gx/update.c); and the source of
# everything in it, ours (source/, the repository) and the others' (upstream/), under a name that nobody takes for the download
set -eE -o pipefail; O=$PWD/out/release P=$PWD/out/release-parts; V=$(sed -n 's/^#define GX_VERSION "\(.*\)"$/\1/p' projects/chromium-nx/gx/version.h); N=nx2-stremio-$V; D=$P/zip; R=$P/$N-source/source
packages=(/arm64/dev/lib/apk/db/installed out/image)   # Alpine's, and where to see which of them have something left in the image
strings nx2-stremio.nro | grep -Fx "GX_VERSION=$V" > /dev/null || { echo "nx2-stremio.nro is not version $V: it was made with GX_VERSION. Delete out/log/console"; exit 1; }
[ -z "$(git status --porcelain)" ] || { git status --short; echo "A release is made of what is committed: commit these changes first"; exit 1; }
read -r url _ < image/usr/share/stremio/app; grep -qF "($url)" README.md || { echo "README.md has another address of Stremio's app than image/usr/share/stremio/app"; exit 1; }
rm -rf $P $O; mkdir -p $D/switch/nx2-stremio $R $O; cp nx2-stremio.{nro,img} $D/switch/nx2-stremio/

python3 -I build/release/licences.py build/release/licences.md ${packages[@]} > $P/licences.md
cmp -s $P/licences.md licences/README.md || { cp $P/licences.md licences/README.md; python3 build/release/texts.py ${packages[@]} licences/alpine
	echo "Alpine's packages are not those of the last release: look at licences/, commit it and make the release again"; exit 1; }
git archive HEAD | tar -x -C $R; cp -r $R/licences $D/; sed '/^<img /,/^Films shown/d' $R/README.md | cat -s > $D/README.md   # without the pictures, which are not in the zip

# sources.py takes a while: again only with another list of packages, or another version of what is fetched
cat $R/licences/README.md $R/build/{release/sources.py,downloads.sh} > $P/list; S=out/sources
cmp -s $P/list $S/list || { rm -rf $S; python3 build/release/sources.py ${packages[@]} $S; cp $P/list $S/list; }
cp -al $S $P/$N-source/upstream; rm $P/$N-source/upstream/list

find $D -exec touch -d @$(git log -1 --format=%ct) {} +; (cd $D; find README.md licences switch | LC_ALL=C sort | TZ=UTC zip -qX -@ $O/$N.zip)   # the same zip for the same commit
tar -C $P --owner=0 --group=0 -cf $O/source-code-for-developers.tar $N-source; ls -la $O
