set -o pipefail   # a failed build or test is one for the caller, too
docker run --rm -e GX_1080P -e FFMPEG=/ff -v /tmp/w/ff/pc:/ff:ro -v /tmp/w/gxsrc:/project:ro -v /tmp/w/gxw:/work -v /tmp/w/build/pc/in-container.sh:/r.sh:ro gx-bench bash /r.sh 2>&1 | grep -E 'error|PASS|FAIL|gmem_low'
