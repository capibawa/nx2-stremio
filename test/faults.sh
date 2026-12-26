# faults.sh WALK: what went wrong in a finished run
cd "$(dirname "$0")/.."; f=a-$1.txt; [ -s $f ] || { echo "$f: no log, the run has not ended"; exit 1; }; tr -c '[:print:]\n' '.' < $f | sed -E 's#https?(:|%3A)[^ ]*#URL#g; s#eyJ[A-Za-z0-9_=%.-]*#KEY#g' > /tmp/m-$1.txt
echo "faults: $(grep -a -c -i 'gx: fault\|fatal\|abort' /tmp/m-$1.txt)"; grep -a -i 'gx: fault\|fatal\|abort' /tmp/m-$1.txt | head -5 | cut -c1-200
grep -a 'E/\|W/MissingApi\|CRITICAL\|WARNING' /tmp/m-$1.txt | sed -E 's/\([ 0-9]+\)//; s/^[.]//; s/[0-9]{2,}/N/g' | sort | uniq -c | sort -rn | head -${2:-25} | cut -c1-190
tail -1 one-$1.log
