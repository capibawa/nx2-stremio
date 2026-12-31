# all.sh [NAME...]: all tests, or these, with a summary: in the container tests (make test, make test only="walks decoder"). What each says is in out/test/NAME.txt,
# what the walks and first starts leave in a folder for each, out/test/WALK
G=projects/chromium-nx/gx; mkdir -p out/test
names=(log nat pace update start screen hevc decoder walks vulkan first)
log() { gcc -Wall -fsanitize=address,undefined -I$G test/log/test.c $G/print.c -o out/test/log && out/test/log; }
nat() { # the first for memory, the second for races
	printf '%s\n' address,undefined thread | xargs -P2 -I{} bash -c 'o=out/test/nat-{}; gcc -g -O1 -Wall -Wno-unused -fsanitize={} -Itest/nat -I'$G' test/nat/test.c -lpthread -o $o && $o'; }
pace() { # the time in the first is made up, the second compares every number, the third looks for races
	cat > out/test/pace.sh <<-END
		gcc -O2 -w -I$G test/pace/test.c -lm -o out/test/pace-films && { out/test/pace-films > out/test/pace-films.txt; r=\$?; tail -n 1 out/test/pace-films.txt; exit \$r; }
		gcc -g -w -fsanitize=address,undefined -I$G test/pace/bits.c $G/pace.c -lm -o out/test/pace-bits && out/test/pace-bits
		gcc -g -w -fsanitize=thread -I$G test/pace/queue.c $G/pace.c -lpthread -lm -o out/test/pace-queue && out/test/pace-queue
	END
	xargs -P3 -d'\n' -n1 bash -c < out/test/pace.sh; }
update() { python3 test/update/test.py; }
start() { bash test/start/run.sh; }
screen() { nice -n 19 bash test/screen/run.sh; }   # as hevc
hevc() { nice -n 19 bash test/hevc.sh; }   # the decoder's test beside them measures time
decoder() { bash test/films.sh && bash test/decoder/run.sh; }
walks() { # the longest first
	bash test/films.sh && printf '%s\n' walk.sh\ {vlc,leave,browse,osd43,pages14,set9} {home,search}.sh walk.sh\ {scroll,search14} | xargs -P${AT_ONCE:-3} -I{} bash -c 'bash test/{}'; }
vulkan() { bash test/films.sh && bash test/vulkan.sh; }
first() { AT_ONCE=1 nice -n 19 bash test/first.sh; }   # it compiles the app, beside the walks: with too little of the processors, an app that is well looks like one that leaks (run.sh)

# at the same time what does not disturb each other: pace measures time. vulkan draws with the processors, all of them. All one by one if there are fewer than four processors, or less than 12 GB of free memory
awk '/MemAvailable/ {exit $2<12e6}' /proc/meminfo && [ $(nproc) -ge 4 ] && groups=("log nat update start screen hevc decoder" pace vulkan "walks first") || { groups=(${names[@]}); export AT_ONCE=1; }
one() { local t=$SECONDS r=ok; $1 > out/test/$1.txt 2>&1 || r=FAILED; printf '%-8s %-7s %4d s\n' $1 $r $((SECONDS-t)) > out/test/$1.result; echo "== $1"; cat out/test/$1.txt out/test/$1.result; }
wanted=" ${*:-${names[*]}} "; for n in $wanted; do rm -f out/test/$n.result; done
for group in "${groups[@]}"; do for n in $group; do [[ $wanted != *" $n "* ]] || one $n & done; wait; done
echo; for n in $wanted; do cat out/test/$n.result; done; ! grep -q FAILED $(printf 'out/test/%s.result ' $wanted)
