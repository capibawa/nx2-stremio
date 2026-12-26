# sources.sh: the projects that we change, with our patches in them. Each run writes what is changed there to patches/, committed there or not. After a
# git pull that brought another patch or version, the project is fetched again, unless it has changes of yours, too. In its .git, so that they are there
# as long as the project is: state, the version and the patch it was at last; made, what `git diff` makes of that patch, which can look different
set -e; cd "$(dirname "$0")/.."
projects='gxsrc chromium-nx https://github.com/shodowlo/chromium-nx b76cc0ac638311e4b73c84c3e06bef0f3fac0eed
atlsrc android_translation_layer https://gitlab.com/android_translation_layer/android_translation_layer.git 2db81583224fa23503ef38ada9dcc25340a5652a
art/rel art_standalone https://gitlab.com/android_translation_layer/art_standalone.git a1edfc40e8cea3644d80e4e776d3fa7fc397a1c2
ff/ffmpeg-9.1 ffmpeg https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz 1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433'
repo() { git -C $folder --git-dir=$PWD/$git --work-tree=. "$@"; }
since() { repo add -N .; repo diff --binary --no-ext-diff --no-color --src-prefix=a/ --dst-prefix=b/ $1; }   # whatever the user's settings for git are

while read -r folder patch from version; do
	p=patches/$patch.patch git=$folder/.git; [[ $folder != ff/* ]] || git=ff/git   # FFmpeg's build would take its version from a .git in its folder
	old=$git/state made=$git/made new=$folder.new now=$folder.now
	mkdir -p $(dirname $folder); { echo $version; cat $p; } > $new
	if [ -d $folder ] && [ -e $old ]; then
		since base > $now
		if cmp -s $new $old; then
			cmp -s $now $made || { cp $now $p; { echo $version; cat $p; } > $old; echo "$p: written from $folder"; }
			mv $now $made; rm $new; continue
		fi
		if { head -1 $old; cat $now; } | cmp -s - $new; then mv $now $made; mv $new $old; continue; fi
		if ! cmp -s $now $made; then   # only what is new since the old patch: all of it would not go into a project with the new one
			tree=$(export GIT_INDEX_FILE=$PWD/$git/patched; repo read-tree base; repo apply --cached --whitespace=nowarn $PWD/$made; repo write-tree)
			since $tree > $folder.yours; rm $now $new
			echo "$p has changed, and so has $folder, which was made from the old one. Your changes are also in $folder.yours. To put them on top of the new patch: rm $old; bash build/sources.sh; patch -d $folder -p1 < $folder.yours"; exit 1
		fi
		rm $now
	fi
	echo "$folder: fetched"; rm -rf $old $folder $git
	case $from in
	*.tar.xz) curl --retry 5 -sSfL -o $folder.tar.xz $from; echo "$version  $folder.tar.xz" | sha256sum -c --quiet; tar xf $folder.tar.xz -C $(dirname $folder)
		git init -q --bare $git; git --git-dir=$git config core.bare false; echo hevcdsp_inter_10_neon.c > $git/info/exclude   # ffmpeg-console.sh copies it there
		repo add -A; repo -c user.name=- -c user.email=- commit -qm $version;;
	*) git init -q $folder; repo fetch -q --depth 1 $from $version; repo checkout -q FETCH_HEAD;;
	esac
	repo tag base; repo apply -N --whitespace=nowarn "$PWD/$p"; since base > $made; mv $new $old
done <<< "$projects"
