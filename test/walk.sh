# walk.sh WALK EACH [env...]: one scripted run on the built image, with a summary. Pictures: one-WALK.png. LANE=1..: runs side by side
W=$1; E=$2; shift 2; cd "$(dirname "$0")/.."; export LANE
T=$(awk '{x=$1} END{print int(x/1000)+15}' test/presses/$W.txt); K=$(dmesg | grep -c 'Out of memory: Killed')
env "$@" GX_VIDEO=1 GX_AUDIO=/work/audio$LANE.raw GX_FRAMES_EACH=$E GX_INPUT=/presses/$W.txt timeout ${MAXT:-290} bash test/signed-in.sh $T 20 > ram$LANE.log 2>&1
[ $(dmesg | grep -c 'Out of memory: Killed') = $K ] || echo "NOT VALID: the PC ran out of memory and ended a run (it looks like a freeze)"
cp a$LANE.txt a-$W.txt; grep -a '^\S*\s*\(FATAL\|Fatal\)\|FATAL EXC\|Fatal signal\|gx: fault\|gx: .*ended by\|NoSuchMethod\|NoClassDef\|AbstractMethod\|IncompatibleClass\|System.exit called\|Exception: $' a$LANE.txt | cut -c1-180 | sort | uniq -c | head -8
grep -a 'moving:' a$LANE.txt | tail -1; echo "$W: ran $T s, $(ls gxw/$LANE/frames | wc -l) pictures kept, last log time $(grep -a -o '^\[ *[0-9.]*\]' a$LANE.txt | tail -1)"
python3 test/sheet.py one-$W.png $(ls gxw/$LANE/frames | sed 's/[^0-9]//g' | sort -n | tail -${LAST:-40} | head -1) ${STEP:-1} 8
