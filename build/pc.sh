cd "$(dirname "$0")/.."; TOP=$PWD
set -o pipefail   # a failed build or test is one for the caller, too
docker run --rm $STOP -e GX_1080P -e FFMPEG=/ff -v $TOP/ff/pc:/ff:ro -v $TOP/gxsrc:/project:ro -v $TOP/gxw:/work -v $TOP/build/pc/in-container.sh:/r.sh:ro gx-bench bash /r.sh 2>&1 | grep -E 'error|PASS|FAIL|gmem_low'
