#!/bin/bash
# setup.sh: makes the work folder /tmp/w that all scripts expect: this repository, and in it the sources we changed at the versions we used
set -eu
here=$(cd "$(dirname "$0")" && pwd); W=/tmp/w
[ ! -e $W ] || { echo "$W is there already. To begin again, remove it, after a look for mounts in it: grep $W /proc/mounts"; exit 1; }
mkdir $W; cp -a "$here"/{BUILDING.md,LICENSE,README.md,setup.sh,build,image,licences,patches,screenshots,src,test,tools} $W/
git init -q $W; git -C $W add -A   # build/source.sh takes back into the repository what is listed here
mkdir -p $W/{a64,ff,gxw,mock,start/test}

get() { # FOLDER REPOSITORY COMMIT PATCH
	git init -q $W/$1
	git -C $W/$1 fetch -q --depth 1 $2 $3
	git -C $W/$1 checkout -q FETCH_HEAD
	git -C $W/$1 apply "$here/patches/$4"
}
get gxsrc https://github.com/shodowlo/chromium-nx b76cc0ac638311e4b73c84c3e06bef0f3fac0eed chromium-nx.patch
get atlsrc https://gitlab.com/android_translation_layer/android_translation_layer.git 2db81583224fa23503ef38ada9dcc25340a5652a android_translation_layer.patch
get art/rel https://gitlab.com/android_translation_layer/art_standalone.git a1edfc40e8cea3644d80e4e776d3fa7fc397a1c2 art_standalone.patch

cd $W/ff
curl -sSfLO https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz
echo "1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433  ffmpeg-9.1.tar.xz" | sha256sum -c
tar xf ffmpeg-9.1.tar.xz
patch -s -d ffmpeg-9.1 -p1 < "$here/patches/ffmpeg.patch"

mkdir -p $W/apk
read -r url size sum < $W/image/app   # the version that the console fetches, too
curl -sSfL -o $W/apk/tv.apk $url
echo "$sum  $W/apk/tv.apk" | sha256sum -c
