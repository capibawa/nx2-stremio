# all.sh [NAME...]: all tests, or these, with a summary: in the container tests (make test, make test only="walks decoder"). What each says is in out/test/NAME.txt,
# what the walks and first starts leave in a folder for each, out/test/WALK
G=projects/chromium-nx/gx; mkdir -p out/test
names=(log pace update start hevc decoder walks first)
log() { gcc -Wall -fsanitize=address,undefined -I$G test/log/test.c $G/print.c -o out/test/log && out/test/log; }
pace() { # the time in the first is made up, the second compares every number, the third looks for races
	cat > out/test/pace.sh <<-END
		gcc -O2 -w -I$G test/pace/test.c -lm -o out/test/pace-films && { out/test/pace-films > out/test/pace-films.txt; r=\$?; tail -n 1 out/test/pace-films.txt; exit \$r; }
		gcc -g -w -fsanitize=address,undefined -I$G test/pace/bits.c $G/pace.c -lm -o out/test/pace-bits && out/test/pace-bits
		gcc -g -w -fsanitize=thread -I$G test/pace/queue.c $G/pace.c -lpthread -lm -o out/test/pace-queue && out/test/pace-queue
	END
	xargs -P3 -d'\n' -n1 bash -c < out/test/pace.sh; }
update() { python3 test/update/test.py; }
start() { bash test/start/run.sh; }
hevc() { bash test/hevc.sh; }
decoder() { bash test/films.sh && bash test/decoder/run.sh; }
walks() { # two at once if there is memory for it, the longest first
	bash test/films.sh && printf '%s\n' walk.sh\ {pages14,browse,set9,osd43,leave} {home,search}.sh walk.sh\ {scroll,search14} | xargs -P$(awk '/MemAvailable/ {print 1+($2>9e6)}' /proc/meminfo) -I{} bash -c 'bash test/{}'; }
first() { bash test/first.sh; }

bad=0; for n in ${@:-${names[@]}}; do
	echo "== $n"; t=$SECONDS; $n 2>&1 | tee out/test/$n.txt; [ ${PIPESTATUS[0]} = 0 ] && r=ok || { r=FAILED; bad=1; }; summary+="$(printf '%-8s %-7s %4d s' $n $r $((SECONDS-t)))"$'\n'
done
echo; echo "$summary"; exit $bad
