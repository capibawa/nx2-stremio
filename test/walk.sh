# walk.sh WALK[:EACH]...: Stremio used with the buttons in presses/WALK.txt, every EACHth picture kept (25). In out/test/WALK: the log, the pictures (frames/ and,
# small and numbered, sheet.png) and faults, what the log complains of, by number. FILM: another film than long.mkv. Fails if a walk did not go to its end or had a fault
# With FILM=none.mp4 NONE_FOR='mpv|VLC|vlc|Lavf' the walk errpick plays in VLC and errpick4 in MPV
# A walk that begins with "see" presses its buttons from when the home page is there, the others at fixed times. In leave, vlc, osd43 and vulkan a film has to play, and to be left without an error
bad=0
for walk in "$@"; do began=$SECONDS W=${walk%:*} EACH=${walk#$W}; EACH=${EACH#:}; R=out/test/$W; F=test/presses/$W.txt; mkdir -p $R; rm -f $R/audio.raw
	S=$(awk '$2=="see" {sum+=$1} {x=$1} END {print int((sum+x)/1000)+15}' $F); [[ $(tail -n 1 $F) = *\ @(quit|stop) ]] && ends=0 || ends=137   # killed when its time is over
	killed=$(dmesg | grep -c 'Out of memory: Killed')
	GX_VIDEO=1 GX_AUDIO=$PWD/$R/audio.raw GX_FRAMES_EACH=${EACH:-25} GX_SCREEN=${GX_SCREEN:-60} GX_INPUT=$PWD/$F RATE=${RATE:-20000} DIRECT=1 FIRST=${FILM:-long.mkv} bash test/run.sh $W $S; status=$?
	python3 test/sheet.py $R ${LAST:-60}; n=$(ls $R/frames | wc -l) faults=$(grep -a -c -i 'gx: fault\|fatal\|abort' $R/log)
	{ grep -a -i 'gx: fault\|fatal\|abort\|NoSuchMethod\|NoClassDef\|AbstractMethod\|IncompatibleClass' $R/log
	  grep -a 'E/\|W/MissingApi\|CRITICAL\|WARNING' $R/log | sed -E 's/\([ 0-9]+\)//; s/^[.]//; s/[0-9]{2,}/N/g; s#https?(:|%3A)[^ ]*#URL#g' | sort | uniq -c | sort -rn; } | cut -c1-200 > $R/faults
	if [ $(dmesg | grep -c 'Out of memory: Killed') != $killed ]; then result="not valid: the PC ran out of memory"
	elif [ $status != $ends ]; then result="ended with $status in place of $ends"
	elif [ $faults != 0 ]; then result="$faults faults"
	elif grep -a -q 'did not close by itself' $R/log; then result="stayed open when asked to close"
	elif [ $n = 0 ]; then result="no pictures"
	elif [[ $W = @(leave|vlc|osd43|vulkan) && ! -s $R/audio.raw ]]; then result="no film played"
	elif [[ $W = vlc ]] && ! grep -a -q 'I/FilmServer.*a film of' $R/log; then result="VLC got the film by itself"
	elif [[ $W = @(leave|vlc) && $(grep -a -c 'decoder . opened' $R/log) != $(grep -a -c 'decoder . closed' $R/log) ]]; then result="a decoder stayed open"
	elif [[ $W = @(leave|vlc|osd43|vulkan) ]] && grep -a -q 'Playback error' $R/log; then result="the player failed"
	else result=; fi
	[ -z "$result" ] || bad=1
	echo "${result:-ok}: $W, $((SECONDS-began)) s, $n pictures; $(grep -a 'moving:' $R/log | tail -n 1)"
done; exit $bad
