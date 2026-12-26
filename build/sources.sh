# sources.sh: the projects that we change, in projects/, with our patches in them. Each run writes what is changed there to patches/, committed there or not.
# After a git pull that brought another patch or version, the project is fetched again, unless it has changes of yours, too. In its .git: state, the version
# and the patch it was at last; made, what `git diff` makes of that patch, which can look different
set -e; cd "$(dirname "$0")/.."
projects='chromium-nx b76cc0ac638311e4b73c84c3e06bef0f3fac0eed https://github.com/shodowlo/chromium-nx
android_translation_layer 2db81583224fa23503ef38ada9dcc25340a5652a https://gitlab.com/android_translation_layer/android_translation_layer.git
art_standalone a1edfc40e8cea3644d80e4e776d3fa7fc397a1c2 https://gitlab.com/android_translation_layer/art_standalone.git
ffmpeg 74e4393595cf2b5857f0da925c4e0dd74ea306e5 https://github.com/FFmpeg/FFmpeg'   # 9.1
repo() { git -C $folder --git-dir=.git --work-tree=. "$@"; }   # never the repository around it
since() { repo add -N .; repo diff --binary --no-ext-diff --no-color --src-prefix=a/ --dst-prefix=b/ $1; }   # whatever the user's settings for git are

mkdir -p projects
while read -r name version from; do
	folder=projects/$name p=patches/$name.patch old=projects/$name/.git/state made=projects/$name/.git/made new=projects/$name.new now=projects/$name.now
	{ echo $version; cat $p; } > $new
	if [ -e $old ]; then
		since base > $now
		if cmp -s $new $old; then
			cmp -s $now $made || { cp $now $p; { echo $version; cat $p; } > $old; echo "$p: written from $folder"; }
			mv $now $made; rm $new; continue
		fi
		if { head -1 $old; cat $now; } | cmp -s - $new; then mv $now $made; mv $new $old; continue; fi
		if ! cmp -s $now $made; then   # only what is new since the old patch: all of it would not go into a project with the new one
			tree=$(export GIT_INDEX_FILE=$PWD/$folder/.git/patched; repo read-tree base; repo apply --cached --whitespace=nowarn $PWD/$made; repo write-tree)
			since $tree > $folder.yours; rm $now $new
			echo "$p has changed, and so has $folder, which was made from the old one. Your changes are also in $folder.yours. To put them on top of the new patch: rm $old; bash build/sources.sh; patch -d $folder -p1 < $folder.yours"; exit 1
		fi
		rm $now
	fi
	echo "$folder: fetched"; rm -rf $old $folder; git init -q $folder; repo fetch -q --depth 1 $from $version; repo checkout -q FETCH_HEAD
	repo tag base; repo apply --index --whitespace=nowarn $PWD/$p; since base > $made; mv $new $old
done <<< "$projects"
