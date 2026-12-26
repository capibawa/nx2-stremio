# source.sh FOLDER: writes the repository from the work folder: patches/ from the changed projects, the rest as it is there (all that
# `git -C /tmp/w ls-files` names: add a new file with `git -C /tmp/w add FILE`)
set -eE -o pipefail
cd /tmp/w; R=$(realpath "$1")
[ -z "$(git -C "$R" status --porcelain -- . 2>/dev/null)" ] || { echo "$R has changes that are not committed"; exit 1; }
for d in gxsrc atlsrc art/rel; do grep -q " $(git -C $d rev-parse HEAD) " setup.sh || { echo "setup.sh has another commit than $d"; exit 1; }; done
N=$(mktemp -d); trap 'rm -rf "$N"' EXIT   # takes the place of what is in FOLDER when all of it is there

git ls-files -z | tar -c --null -T - | tar -x -C $N
(cd gxsrc; git add -N .; git diff --binary HEAD) > $N/patches/chromium-nx.patch
(cd atlsrc; git add -N .; git diff --binary HEAD) > $N/patches/android_translation_layer.patch
(cd art/rel; git diff --binary HEAD) > $N/patches/art_standalone.patch
F=$N/ff; mkdir $F; tar xf ff/ffmpeg-9.1.tar.xz -C $F ffmpeg-9.1/libavcodec/{aarch64,hevc}   # without the file that ffmpeg-console.sh copies there
(cd $F; mv ffmpeg-9.1 a; ln -s /tmp/w/ff/ffmpeg-9.1 b; for d in aarch64 hevc; do diff -ruN -x hevcdsp_inter_10_neon.c {a,b}/libavcodec/$d || [ $? = 1 ]; done) | sed -E '/^diff /d; s/^((---|\+\+\+) [^\t]*)\t.*/\1/' > $N/patches/ffmpeg.patch; rm -r $F

git ls-files -o -x __pycache__ build image src tools ':(glob)test/*.*' test/presses | sed 's/^/not taken, since git does not list it: /'
(cd $N; find . -mindepth 1 -maxdepth 1) | while read f; do rm -rf "$R/$f"; cp -r "$N/$f" "$R/"; done
